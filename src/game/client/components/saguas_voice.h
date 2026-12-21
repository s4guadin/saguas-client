#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_VOICE_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_VOICE_H

#include <engine/sound.h>

#include <game/client/component.h>

#include <SDL_audio.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

struct OpusDecoder;

class ISound;

/* Saguas voice chat: Opus audio carried over the Saguas MQTT relay, captured
 * with SDL and mixed into the engine sound output. */
class CSaguasVoice : public CComponent, public IVoiceAudio
{
public:
	enum class EStatus
	{
		DISABLED,
		NO_ROOM,
		CONNECTING,
		CONNECTED,
	};

	struct SPeerView
	{
		char m_aName[48];
		bool m_Speaking;
	};

	static constexpr int MAX_PEERS = 16;

	CSaguasVoice();
	~CSaguasVoice() override;
	CSaguasVoice(const CSaguasVoice &) = delete;
	CSaguasVoice &operator=(const CSaguasVoice &) = delete;
	int Sizeof() const override { return sizeof(*this); }

	void OnUpdate() override;
	void OnRender() override;
	void OnShutdown() override;

	// IVoiceAudio
	void MixVoice(short *pFinalOut, unsigned Frames, int Rate) override;

	EStatus Status() const { return (EStatus)m_Status.load(std::memory_order_relaxed); }
	bool CaptureReady() const { return m_CaptureReady.load(std::memory_order_relaxed); }
	bool IsTransmitting() const { return m_Transmitting.load(std::memory_order_relaxed); }
	// Microphone loudness of the last frame, in the units of sg_voice_threshold (RMS percent).
	float InputLevel() const { return m_InputLevel.load(std::memory_order_relaxed) / 10.0f; }
	const char *RoomName() const { return m_aRoom; }
	void GetPeers(std::vector<SPeerView> &Out) const;

private:
	struct SPeer
	{
		std::string m_Id;
		char m_aName[48] = "";
		int64_t m_LastPresence = 0;
		int64_t m_LastAudio = 0;
		OpusDecoder *m_pDecoder = nullptr;
		int m_Slot = -1;
		bool m_FirstAudioLogged = false;
	};

	struct SPlaybackSlot
	{
		bool m_Used = false;
		std::vector<int16_t> m_Pcm;
		size_t m_Read = 0;
		double m_Frac = 0.0;
		bool m_Prebuffer = true;
	};

	struct SWanted
	{
		std::string m_Room;
		std::string m_Name;
		std::string m_Broker;
		int m_Port = 1883;
	};

	void EnsureInitialized();
	void StartWorker();
	void StopWorker();
	void OpenCapture();
	void CloseCapture();
	void PushCapture(const int16_t *pSamples, size_t NumSamples);

	void WorkerMain();
	// Returns true if the broker accepted the connection.
	bool RunConnection(const std::string &Host, const std::string &Port, const std::string &Room, const std::string &OwnName, bool CustomBroker);
	SWanted GetWanted() const;
	bool WantedStillCurrent(const std::string &Room, const std::string &Host, const std::string &Port, bool CustomBroker) const;

	SPeer *FindOrCreatePeer(const std::string &Id, int64_t Now);
	void HandlePresence(const std::string &Sender, const char *pData, size_t Size, int64_t Now);
	void HandleAudio(const std::string &Sender, const char *pData, size_t Size, int64_t Now);
	void ExpirePeers(int64_t Now);
	void ResetPeers();
	void DestroyPeer(SPeer &Peer);
	void RebuildRoster(int64_t Now);

	static void SDLCALL CaptureCallback(void *pUser, Uint8 *pStream, int Len);

	bool m_Initialized = false;
	ISound *m_pBoundSound = nullptr;
	std::thread m_Thread;
	char m_aClientId[32] = "";
	char m_aRoom[25] = "";
	bool m_CaptureWarned = false;
	SDL_AudioDeviceID m_CaptureDevice = 0;
	int64_t m_NextCaptureAttempt = 0;
	int64_t m_LastRoomEdit = 0;

	std::atomic<bool> m_Stop{false};
	std::atomic<bool> m_Enabled{false};
	std::atomic<int> m_Status{(int)EStatus::DISABLED};
	std::atomic<bool> m_CaptureReady{false};
	std::atomic<bool> m_Transmitting{false};
	std::atomic<int> m_InputLevel{0};
	std::atomic<bool> m_TransmitAllowed{false};
	std::atomic<bool> m_OpenMic{false};
	std::atomic<bool> m_MicMuted{false};
	std::atomic<bool> m_TestTone{false};
	std::atomic<int> m_OutputVolume{80};
	std::atomic<int> m_Gain{100};
	std::atomic<int> m_Threshold{6};
	std::atomic<int> m_CaptureRate{48000};
	std::atomic<uint32_t> m_CaptureGeneration{0};

	mutable std::mutex m_ConfigMutex;
	SWanted m_Wanted;

	std::mutex m_CaptureMutex;
	std::vector<int16_t> m_CaptureBuf;

	std::mutex m_AudioMutex;
	SPlaybackSlot m_aSlots[MAX_PEERS];

	mutable std::mutex m_RosterMutex;
	std::vector<SPeerView> m_Roster;

	// Worker-only state.
	std::unordered_map<std::string, SPeer> m_Peers;
	int m_BrokerIndex = 0;
};

#endif // GAME_CLIENT_COMPONENTS_SAGUAS_VOICE_H
