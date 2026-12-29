#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_MUSIC_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_MUSIC_H

#include <game/client/component.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

class CSaguasMqtt;
struct OpusDecoder;

/* Shared music: lists who is using the client, sends the sound of the music
 * app to the people who chose to listen, and plays the music of one person.
 *
 * Sharing starts off in every session and sends nothing while nobody listens.
 * The list and buttons are drawn by CSaguasMedia below the player. */
class CSaguasMusic : public CComponent
{
public:
	struct SPerson
	{
		std::string m_Id;
		char m_aName[48] = "";
		bool m_Sharing = false;
		char m_aTitle[128] = "";
		char m_aArtist[128] = "";
	};

	enum class EShareState
	{
		OFF,
		READY,
		SENDING,
		NO_APP,
		UNSUPPORTED,
	};

	~CSaguasMusic() override;
	int Sizeof() const override { return sizeof(*this); }

	void OnUpdate() override;
	void OnShutdown() override;

	// Other users, the ones sharing music first.
	const std::vector<SPerson> &People() const { return m_vPeople; }
	bool IsConnected() const { return m_Connected.load(std::memory_order_relaxed); }

	void SetSharing(bool Sharing) { m_Sharing.store(Sharing, std::memory_order_relaxed); }
	bool IsSharing() const { return m_Sharing.load(std::memory_order_relaxed); }
	EShareState ShareState() const { return (EShareState)m_ShareState.load(std::memory_order_relaxed); }
	int NumListeners() const { return m_NumListeners.load(std::memory_order_relaxed); }
	// Names of the people listening to you, as far as they are known.
	const std::vector<std::string> &ListenerNames() const { return m_vListenerNames; }

	// An empty id stops listening.
	void Listen(const std::string &Id);
	const std::string &ListeningTo() const { return m_ListenIdMain; }

	// Called on the audio thread.
	void MixMusic(short *pFinalOut, unsigned Frames, int Rate);

private:
	struct SEntry
	{
		SPerson m_Person;
		int64_t m_LastSeen = 0;
	};

	void StartThreads();
	void StopThreads();
	void NetworkMain();
	void RunSession(CSaguasMqtt &Mqtt);
	void PublishListenerIds();
	void HandleMessage(const std::string &Topic, const char *pData, size_t Size);
	void HandleAudio(const char *pData, size_t Size);
	void ResetPlayback();
	std::string StatePayload();
	void CaptureMain();
	void UpdatePeople();

	bool m_Started = false;
	char m_aClientId[24] = "";
	std::thread m_NetworkThread;
	std::thread m_CaptureThread;
	std::atomic<bool> m_Stop{false};
	std::atomic<bool> m_Enabled{false};
	std::atomic<bool> m_Connected{false};
	std::atomic<bool> m_Sharing{false};
	std::atomic<int> m_ShareState{(int)EShareState::OFF};
	std::atomic<int> m_NumListeners{0};
	std::atomic<int> m_Volume{50};

	// Main thread only.
	std::vector<SPerson> m_vPeople;
	std::vector<std::string> m_vListenerNames;
	std::string m_ListenIdMain;
	int64_t m_NextPeopleUpdate = 0;

	std::mutex m_Mutex; // guards the members below
	std::string m_OwnName;
	std::string m_Broker;
	std::string m_ListenId;
	std::unordered_map<std::string, SEntry> m_Entries;
	std::vector<std::string> m_vOutgoing; // encoded audio from the capture thread
	std::vector<std::string> m_vListenerIds; // written by the network thread

	// Network thread only.
	std::unordered_map<std::string, int64_t> m_Listeners;
	std::string m_ActiveListenId;
	OpusDecoder *m_pDecoder = nullptr;
	bool m_AudioLogged = false;

	std::mutex m_PlaybackMutex; // guards the members below
	std::vector<int16_t> m_vPcm; // stereo
	size_t m_Read = 0; // in frames
	double m_Fraction = 0.0;
	bool m_Buffering = true;
};

#endif
