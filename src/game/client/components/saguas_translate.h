#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_TRANSLATE_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_TRANSLATE_H

#include <engine/console.h>
#include <engine/shared/protocol.h>

#include <game/client/component.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class IHttpRequest;

/* Saguas chat translation.
 *
 * Received player messages get a translated line below the original, and sent
 * messages can be translated before they go out. The free Google endpoint is
 * used first. When it blocks this IP, requests go to the SAGUAS server
 * (sg_account_url), which translates with Cloudflare Workers AI. */
class CSaguasTranslate : public CComponent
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
	void OnShutdown() override;

	// Called for each chat line added from a player message.
	void QueueLine(int LineId, int ClientId, const char *pText);
	// Returns true if the message was taken to be translated and sent later.
	bool QueueOutgoing(int Team, const char *pText);

	// True while the Google endpoint is blocked and the SAGUAS server is used.
	bool UsingFallback() const;

private:
	enum class EService
	{
		GOOGLE,
		SAGUAS,
	};

	struct SJob
	{
		bool m_Outgoing = false;
		int m_LineId = -1;
		int m_Team = 0;
		bool m_Started = false;
		EService m_Service = EService::GOOGLE;
		int64_t m_Deadline = 0;
		char m_aText[MAX_CHAT_LENGTH] = "";
		char m_aTarget[16] = "";
		std::shared_ptr<IHttpRequest> m_pRequest;
	};

	struct SResult
	{
		char m_aText[1024] = "";
		char m_aLanguage[16] = "";
	};

	static void ConTranslateTest(IConsole::IResult *pResult, void *pUserData);

	void Start(SJob &Job);
	// nullopt while waiting, false on failure.
	std::optional<bool> Poll(SJob &Job, SResult &Result, int *pStatus);
	void Finish(SJob &Job, bool Success, const SResult &Result);
	void Remember(const SJob &Job, const char *pTranslation);

	std::vector<SJob> m_vJobs;
	std::unordered_map<std::string, std::string> m_Cache;
	// Your own translated messages, to show the original below the echo.
	std::vector<std::pair<std::string, std::string>> m_vSent;
	int64_t m_NextRequestTime = 0;
	int64_t m_GoogleBlockedUntil = 0;
	int64_t m_LastFailureNotice = 0;
	char m_aTestText[MAX_CHAT_LENGTH] = "";
};

#endif
