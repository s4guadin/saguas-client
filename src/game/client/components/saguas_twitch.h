#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_TWITCH_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_TWITCH_H

#include <base/types.h>

#include <engine/graphics.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <game/client/component.h>

class IHttpRequest;

class CSaguasTwitch : public CComponent
{
public:
	enum class EStatus
	{
		DISCONNECTED,
		CONNECTING,
		CONNECTED,
		ERROR,
		INVALID,
	};

	CSaguasTwitch() = default;
	~CSaguasTwitch() override;
	int Sizeof() const override { return sizeof(*this); }

	CSaguasTwitch(const CSaguasTwitch &) = delete;
	CSaguasTwitch &operator=(const CSaguasTwitch &) = delete;

	bool Connect(const char *pChannel);
	void Disconnect();
	void PlayTestSound();

	EStatus Status() const { return (EStatus)m_Status.load(std::memory_order_relaxed); }
	bool IsBusy() const
	{
		const EStatus Current = Status();
		return Current == EStatus::CONNECTING || Current == EStatus::CONNECTED || Current == EStatus::ERROR;
	}
	const char *StatusText() const { return m_aStatusText; }
	const char *Channel() const { return m_aChannel; }
	bool MatchesChannel(const char *pChannel) const;
	bool IsValidChannel(const char *pChannel) const;
	bool HasAvatar() const { return m_AvatarTexture.IsValid(); }
	IGraphics::CTextureHandle AvatarTexture() const { return m_AvatarTexture; }

	void OnUpdate() override;

private:
	void WorkerMain();
	bool RunConnection(const std::string &Channel, int Generation);
	void SetStatus(EStatus NewStatus) { m_Status.store((int)NewStatus, std::memory_order_relaxed); }
	void UpdateStatusText();
	void DrainMessages();
	void ShutdownSocket();
	void FetchAvatar();
	void UpdateAvatarFetch();
	void PushMessage(std::string &&Line);

	std::thread m_Thread;
	std::atomic<bool> m_Stop{false};
	std::atomic<bool> m_Running{false};
	std::atomic<bool> m_Enabled{false};
	std::atomic<int> m_Status{(int)EStatus::DISCONNECTED};
	std::atomic<int> m_Generation{0};

	std::mutex m_ChannelMutex;
	std::string m_ChannelString;

	std::mutex m_MessagesMutex;
	std::deque<std::string> m_Messages;

	std::mutex m_SocketMutex;
	std::intptr_t m_Socket = -1;

	char m_aChannel[64] = "";
	char m_aStatusText[160] = "";
	bool m_StartupAttempted = false;
	double m_LastSound = 0.0;

	std::shared_ptr<IHttpRequest> m_pAvatarUserRequest;
	std::shared_ptr<IHttpRequest> m_pAvatarImageRequest;
	IGraphics::CTextureHandle m_AvatarTexture;
};

#endif
