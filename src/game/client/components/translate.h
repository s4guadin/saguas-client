/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#ifndef GAME_CLIENT_COMPONENTS_TRANSLATE_H
#define GAME_CLIENT_COMPONENTS_TRANSLATE_H

#include <base/vmath.h>

#include <engine/console.h>
#include <engine/http.h>
#include <engine/shared/protocol.h>

#include <game/client/component.h>
#include <game/client/ui_rect.h>

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct STranslateResult
{
	bool m_Error = false;
	char m_aText[1024] = "";
	char m_aLanguage[16] = "";
};

class ITranslateBackend
{
public:
	virtual ~ITranslateBackend() = default;
	virtual std::optional<bool> Update(STranslateResult &Out) = 0;
	virtual void Abort() = 0;
};

class CTranslate : public CComponent
{
public:
	struct SLanguage
	{
		const char *m_pCode;
		const char *m_pName;
	};

	static const SLanguage *Languages();
	static int NumLanguages();
	static int FindLanguage(const char *pCode);

	int Sizeof() const override { return sizeof(*this); }

	void OnConsoleInit() override;
	void OnReset() override;
	void OnUpdate() override;
	void OnRender() override;
	bool OnCursorMove(float x, float y, IInput::ECursorType CursorType) override;
	void OnShutdown() override;

	void QueueLine(int LineId, const char *pText, bool Test = false);
	bool QueueOutgoing(int Team, const char *pText);

private:
	static void ConTranslateTest(IConsole::IResult *pResult, void *pUserData);
	static void ConTranslateTestOut(IConsole::IResult *pResult, void *pUserData);

	struct SJob
	{
		enum class EType
		{
			INCOMING,
			OUTGOING,
		};

		EType m_Type = EType::INCOMING;
		int m_LineId = -1;
		int m_Team = 0;
		bool m_Test = false;
		bool m_Started = false;
		int64_t m_Deadline = 0;
		char m_aOriginal[MAX_CHAT_LENGTH] = "";
		char m_aTextToTranslate[MAX_CHAT_LENGTH] = "";
		char m_aSource[16] = "";
		char m_aTarget[16] = "";
		std::unique_ptr<ITranslateBackend> m_pBackend;
		STranslateResult m_Result;
	};

	std::unique_ptr<ITranslateBackend> CreateBackend(const char *pText, const char *pSource, const char *pTarget);
	bool BackendReady() const;
	bool IsIgnoredLanguage(const char *pLanguage) const;
	void StartPendingJobs();
	void PollJobs();
	void FinishJob(SJob &Job, bool Success);
	void ApplyIncoming(const SJob &Job, const STranslateResult &Result);
	void ApplyOutgoing(const SJob &Job, const STranslateResult &Result);

	void RenderWindow(vec2 Pos);
	void RenderLanguagePopup(int Popup, const CUIRect &Anchor);

	std::vector<SJob> m_vJobs;
	std::unordered_map<std::string, std::string> m_Cache;
	int64_t m_NextRequestTime = 0;

	bool m_TestPending = false;
	char m_aTestText[MAX_CHAT_LENGTH];
	bool m_OutTestPending = false;
	char m_aOutTestText[MAX_CHAT_LENGTH];

	bool m_WasChatActive = false;
	bool m_MouseDown = false;
	bool m_MouseClicked = false;
	bool m_Dragging = false;
	vec2 m_CursorPos = vec2(0.0f, 0.0f);
	vec2 m_DragOffset = vec2(0.0f, 0.0f);
};

#endif
