#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_LIVE_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_LIVE_H

#include <engine/console.h>

#include <game/client/component.h>

#include <memory>

class IHttpRequest;

/* Tells the players on the server about your Twitch stream in the public chat.
 * Only while the channel is live, and with a minimum time between messages. */
class CSaguasLive : public CComponent
{
public:
	enum class EState
	{
		UNKNOWN,
		OFFLINE,
		LIVE,
	};

	CSaguasLive() = default;
	~CSaguasLive() override;
	int Sizeof() const override { return sizeof(*this); }

	CSaguasLive(const CSaguasLive &) = delete;
	CSaguasLive &operator=(const CSaguasLive &) = delete;

	void OnConsoleInit() override;
	void OnUpdate() override;
	void OnStateChange(int NewState, int OldState) override;

	EState State() const { return m_State; }
	// The message as the other players see it, empty without a channel.
	void Message(char *pBuf, int BufSize) const;
	// By hand, does not ask if the channel is live.
	bool CanSendNow() const;
	void SendNow();

private:
	static void ConSend(IConsole::IResult *pResult, void *pUserData);
	void Ask();
	void HandleResponse();
	bool HasListeners() const;

	std::shared_ptr<IHttpRequest> m_pRequest;
	EState m_State = EState::UNKNOWN;
	char m_aChannel[64] = "";
	int64_t m_NextRequest = 0;
	int64_t m_LastAnswer = 0;
	int64_t m_JoinTime = 0;
	int64_t m_LastSent = 0;
};

#endif
