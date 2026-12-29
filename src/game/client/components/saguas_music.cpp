#include "saguas_music.h"

#include "saguas_app_audio.h"
#include "saguas_media.h"
#include "saguas_mqtt.h"

#include <base/log.h>
#include <base/secure.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/shared/config.h>
#include <engine/shared/json.h>
#include <engine/shared/jsonwriter.h>

#include <game/client/gameclient.h>

extern "C" {
#include <opus.h>
}

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>

namespace
{
	// state/<id>: name and song. listen/<id>: who listens to <id>. audio/<id>: Opus.
	const std::string TOPIC_STATE = "saguas/v1/music/state/";
	const std::string TOPIC_LISTEN = "saguas/v1/music/listen/";
	const std::string TOPIC_AUDIO = "saguas/v1/music/audio/";

	struct SBroker
	{
		const char *m_pHost;
		const char *m_pPort;
	};
	constexpr SBroker PUBLIC_BROKERS[] = {
		{"broker.hivemq.com", "1883"},
		{"test.mosquitto.org", "1883"},
		{"broker.emqx.io", "1883"},
	};

	constexpr int SAMPLE_RATE = CSaguasAppAudio::SAMPLE_RATE;
	constexpr int FRAME_SAMPLES = SAMPLE_RATE * 120 / 1000; // broker.emqx.io drops everything above about 10 messages per second
	constexpr int BITRATE = 96000;
	constexpr int STATE_INTERVAL_SECONDS = 4;
	constexpr int PERSON_TIMEOUT_SECONDS = 14;
	constexpr size_t MAX_PEOPLE = 128;
	constexpr size_t MAX_PENDING_BYTES = 32 * 1024;
	constexpr size_t BUFFER_FRAMES = SAMPLE_RATE / 2;
	constexpr size_t MAX_BUFFER_FRAMES = SAMPLE_RATE * 2;

	bool ValidId(const std::string &Id)
	{
		return !Id.empty() && Id.size() <= 32 && std::all_of(Id.begin(), Id.end(), [](char c) {
			return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z');
		});
	}

	// Text from other clients or media apps: valid UTF-8 without control characters.
	template<int Size>
	void CopyClean(char (&aOut)[Size], const char *pText)
	{
		aOut[0] = '\0';
		if(pText == nullptr || !str_utf8_check(pText))
			return;
		str_copy(aOut, pText);
		str_utf8_fix_truncation(aOut);
		for(char *p = aOut; *p != '\0'; p++)
			if((unsigned char)*p < 0x20 || *p == 0x7F)
				*p = ' ';
		str_utf8_trim_right(aOut);
	}

	const char *JsonText(const json_value *pObject, const char *pKey)
	{
		const json_value *pValue = json_object_get(pObject, pKey);
		return pValue->type == json_string ? json_string_get(pValue) : "";
	}
} // namespace

CSaguasMusic::~CSaguasMusic()
{
	StopThreads();
}

void CSaguasMusic::OnShutdown()
{
	StopThreads();
}

void CSaguasMusic::StartThreads()
{
	m_Started = true;
	unsigned char aRandom[6];
	secure_random_fill(aRandom, sizeof(aRandom));
	str_format(m_aClientId, sizeof(m_aClientId), "sgm%02x%02x%02x%02x%02x%02x", aRandom[0], aRandom[1], aRandom[2], aRandom[3], aRandom[4], aRandom[5]);
	m_NetworkThread = std::thread(&CSaguasMusic::NetworkMain, this);
	m_CaptureThread = std::thread(&CSaguasMusic::CaptureMain, this);
}

void CSaguasMusic::StopThreads()
{
	m_Stop.store(true);
	if(m_NetworkThread.joinable())
		m_NetworkThread.join();
	if(m_CaptureThread.joinable())
		m_CaptureThread.join();
}

void CSaguasMusic::OnUpdate()
{
	const bool Enabled = g_Config.m_SgPresence != 0 && g_Config.m_SgMediaPlayer != 0 && Client()->State() == IClient::STATE_ONLINE;
	m_Volume.store(g_Config.m_SgMusicVolume, std::memory_order_relaxed);
	if(!m_Started)
	{
		if(!Enabled)
			return;
		StartThreads();
	}
	m_Enabled.store(Enabled);

	const int64_t Now = time_get();
	if(Now < m_NextPeopleUpdate)
		return;
	m_NextPeopleUpdate = Now + time_freq() / 4;

	char aName[48];
	CopyClean(aName, Client()->PlayerName());
	{
		std::lock_guard<std::mutex> Lock(m_Mutex);
		m_OwnName = aName;
		m_Broker = g_Config.m_SgMusicBroker;
	}
	UpdatePeople();
}

void CSaguasMusic::UpdatePeople()
{
	m_vPeople.clear();
	m_vListenerNames.clear();
	bool ListeningFound = false;
	{
		std::lock_guard<std::mutex> Lock(m_Mutex);
		const int64_t Oldest = time_get() - time_freq() * PERSON_TIMEOUT_SECONDS;
		for(auto It = m_Entries.begin(); It != m_Entries.end();)
		{
			if(It->second.m_LastSeen < Oldest)
			{
				It = m_Entries.erase(It);
				continue;
			}
			m_vPeople.push_back(It->second.m_Person);
			ListeningFound |= It->first == m_ListenIdMain && It->second.m_Person.m_Sharing;
			++It;
		}
		for(const std::string &Id : m_vListenerIds)
		{
			const auto It = m_Entries.find(Id);
			if(It != m_Entries.end() && It->second.m_Person.m_aName[0] != '\0')
				m_vListenerNames.emplace_back(It->second.m_Person.m_aName);
		}
	}
	std::sort(m_vListenerNames.begin(), m_vListenerNames.end(), [](const std::string &a, const std::string &b) {
		return str_comp_nocase(a.c_str(), b.c_str()) < 0;
	});
	std::sort(m_vPeople.begin(), m_vPeople.end(), [](const SPerson &a, const SPerson &b) {
		if(a.m_Sharing != b.m_Sharing)
			return a.m_Sharing;
		const int Order = str_comp_nocase(a.m_aName, b.m_aName);
		return Order != 0 ? Order < 0 : a.m_Id < b.m_Id;
	});
	if(!m_ListenIdMain.empty() && !ListeningFound)
		Listen("");
}

void CSaguasMusic::Listen(const std::string &Id)
{
	m_ListenIdMain = Id;
	std::lock_guard<std::mutex> Lock(m_Mutex);
	m_ListenId = Id;
}

void CSaguasMusic::NetworkMain()
{
	size_t BrokerIndex = 0;
	while(!m_Stop.load())
	{
		if(!m_Enabled.load())
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			continue;
		}

		std::string Host = PUBLIC_BROKERS[BrokerIndex].m_pHost;
		std::string Port = PUBLIC_BROKERS[BrokerIndex].m_pPort;
		{
			std::lock_guard<std::mutex> Lock(m_Mutex);
			const size_t Colon = m_Broker.find(':');
			if(Colon != std::string::npos)
			{
				Host = m_Broker.substr(0, Colon);
				Port = m_Broker.substr(Colon + 1);
			}
		}

		CSaguasMqtt Mqtt;
		const bool Connected = Mqtt.Connect(Host.c_str(), Port.c_str(), m_aClientId);
		if(Connected)
		{
			log_info("saguas/music", "connected to %s:%s", Host.c_str(), Port.c_str());
			m_Connected.store(true);
			RunSession(Mqtt);
			m_Connected.store(false);
		}
		// Everyone must meet on the same broker, see CSaguasVoice::WorkerMain.
		BrokerIndex = Connected ? 0 : (BrokerIndex + 1) % std::size(PUBLIC_BROKERS);

		for(int i = 0; i < 20 && !m_Stop.load() && m_Enabled.load(); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
}

std::string CSaguasMusic::StatePayload()
{
	std::string Name;
	{
		std::lock_guard<std::mutex> Lock(m_Mutex);
		Name = m_OwnName;
	}
	const bool Sharing = IsSharing();
	char aTitle[128] = "";
	char aArtist[128] = "";
	if(Sharing)
	{
		// The song is only told to others while sharing.
		const CSaguasMedia::SNowPlaying Playing = GameClient()->m_SaguasMedia.NowPlaying();
		if(Playing.m_Playing)
		{
			CopyClean(aTitle, Playing.m_aTitle);
			CopyClean(aArtist, Playing.m_aArtist);
		}
	}
	CJsonStringWriter Json;
	Json.BeginObject();
	Json.WriteAttribute("name");
	Json.WriteStrValue(Name.c_str());
	Json.WriteAttribute("sharing");
	Json.WriteBoolValue(Sharing);
	Json.WriteAttribute("title");
	Json.WriteStrValue(aTitle);
	Json.WriteAttribute("artist");
	Json.WriteStrValue(aArtist);
	Json.EndObject();
	return Json.GetOutputString();
}

void CSaguasMusic::RunSession(CSaguasMqtt &Mqtt)
{
	const int64_t Freq = time_freq();
	Mqtt.Subscribe(TOPIC_STATE + "+");
	Mqtt.Subscribe(TOPIC_LISTEN + m_aClientId);

	std::string LastState;
	int64_t LastStateCheck = 0;
	int64_t LastStateSent = 0;
	int64_t LastListenSent = 0;
	const CSaguasMqtt::FOnMessage OnMessage = [this](const std::string &Topic, const char *pData, size_t Size) {
		HandleMessage(Topic, pData, Size);
	};

	while(!m_Stop.load() && m_Enabled.load())
	{
		if(!Mqtt.Poll(15, OnMessage))
			break;
		const int64_t Now = time_get();

		if(Now - LastStateCheck > Freq / 2)
		{
			LastStateCheck = Now;
			std::string State = StatePayload();
			if(State != LastState || Now - LastStateSent > Freq * STATE_INTERVAL_SECONDS)
			{
				Mqtt.Publish(TOPIC_STATE + m_aClientId, State);
				LastState = std::move(State);
				LastStateSent = Now;
			}

			for(auto It = m_Listeners.begin(); It != m_Listeners.end();)
				It = Now - It->second > Freq * PERSON_TIMEOUT_SECONDS ? m_Listeners.erase(It) : std::next(It);
			m_NumListeners.store((int)m_Listeners.size());
			PublishListenerIds();
		}

		std::string ListenId;
		std::vector<std::string> vOutgoing;
		{
			std::lock_guard<std::mutex> Lock(m_Mutex);
			ListenId = m_ListenId;
			vOutgoing.swap(m_vOutgoing);
		}

		if(ListenId != m_ActiveListenId)
		{
			if(!m_ActiveListenId.empty())
			{
				Mqtt.Unsubscribe(TOPIC_AUDIO + m_ActiveListenId);
				Mqtt.Publish(TOPIC_LISTEN + m_ActiveListenId, std::string("0") + m_aClientId);
			}
			ResetPlayback();
			m_ActiveListenId = ListenId;
			if(!m_ActiveListenId.empty())
				Mqtt.Subscribe(TOPIC_AUDIO + m_ActiveListenId);
			LastListenSent = 0;
		}
		if(!m_ActiveListenId.empty() && (LastListenSent == 0 || Now - LastListenSent > Freq * STATE_INTERVAL_SECONDS))
		{
			Mqtt.Publish(TOPIC_LISTEN + m_ActiveListenId, std::string("1") + m_aClientId);
			LastListenSent = Now;
		}

		for(const std::string &Packet : vOutgoing)
			if(Mqtt.PendingBytes() < MAX_PENDING_BYTES)
				Mqtt.Publish(TOPIC_AUDIO + m_aClientId, Packet);
	}

	// An empty state means "left".
	if(!m_ActiveListenId.empty())
		Mqtt.Publish(TOPIC_LISTEN + m_ActiveListenId, std::string("0") + m_aClientId);
	Mqtt.Publish(TOPIC_STATE + m_aClientId, "");
	ResetPlayback();
	m_ActiveListenId.clear();
	m_Listeners.clear();
	m_NumListeners.store(0);
	PublishListenerIds();
	std::lock_guard<std::mutex> Lock(m_Mutex);
	m_Entries.clear();
}

void CSaguasMusic::PublishListenerIds()
{
	std::vector<std::string> vIds;
	vIds.reserve(m_Listeners.size());
	for(const auto &[Id, LastSeen] : m_Listeners)
		vIds.push_back(Id);
	std::lock_guard<std::mutex> Lock(m_Mutex);
	m_vListenerIds = std::move(vIds);
}

void CSaguasMusic::HandleMessage(const std::string &Topic, const char *pData, size_t Size)
{
	if(Topic.compare(0, TOPIC_AUDIO.size(), TOPIC_AUDIO) == 0)
	{
		if(!m_ActiveListenId.empty() && Topic.compare(TOPIC_AUDIO.size(), std::string::npos, m_ActiveListenId) == 0)
			HandleAudio(pData, Size);
		return;
	}
	if(Topic.compare(0, TOPIC_LISTEN.size(), TOPIC_LISTEN) == 0)
	{
		if(Size < 2 || Size > 33)
			return;
		const std::string Id(pData + 1, Size - 1);
		if(!ValidId(Id))
			return;
		if(pData[0] != '1')
			m_Listeners.erase(Id);
		else if(m_Listeners.size() < MAX_PEOPLE || m_Listeners.contains(Id))
			m_Listeners[Id] = time_get();
		m_NumListeners.store((int)m_Listeners.size());
		PublishListenerIds();
		return;
	}
	if(Topic.compare(0, TOPIC_STATE.size(), TOPIC_STATE) != 0 || Size > 2048)
		return;

	const std::string Id = Topic.substr(TOPIC_STATE.size());
	if(!ValidId(Id) || Id == m_aClientId)
		return;
	SEntry Entry;
	Entry.m_LastSeen = time_get();
	if(Size > 0)
	{
		json_value *pRoot = JsonParse(pData, Size);
		if(pRoot == nullptr)
			return;
		if(pRoot->type == json_object)
		{
			Entry.m_Person.m_Id = Id;
			CopyClean(Entry.m_Person.m_aName, JsonText(pRoot, "name"));
			CopyClean(Entry.m_Person.m_aTitle, JsonText(pRoot, "title"));
			CopyClean(Entry.m_Person.m_aArtist, JsonText(pRoot, "artist"));
			const json_value *pSharing = json_object_get(pRoot, "sharing");
			Entry.m_Person.m_Sharing = pSharing->type == json_boolean && json_boolean_get(pSharing) != 0;
		}
		json_value_free(pRoot);
	}

	std::lock_guard<std::mutex> Lock(m_Mutex);
	if(Entry.m_Person.m_aName[0] == '\0')
		m_Entries.erase(Id);
	else if(m_Entries.size() < MAX_PEOPLE || m_Entries.contains(Id))
		m_Entries[Id] = std::move(Entry);
}

void CSaguasMusic::HandleAudio(const char *pData, size_t Size)
{
	if(Size == 0 || Size > 4000)
		return;
	if(m_pDecoder == nullptr)
	{
		int Error = 0;
		m_pDecoder = opus_decoder_create(SAMPLE_RATE, 2, &Error);
		if(m_pDecoder == nullptr)
			return;
	}
	int16_t aPcm[FRAME_SAMPLES * 2 * 2];
	const int Frames = opus_decode(m_pDecoder, (const unsigned char *)pData, (opus_int32)Size, aPcm, (int)std::size(aPcm) / 2, 0);
	if(Frames <= 0)
		return;
	if(!m_AudioLogged)
	{
		m_AudioLogged = true;
		log_info("saguas/music", "receiving music");
	}

	std::lock_guard<std::mutex> Lock(m_PlaybackMutex);
	m_vPcm.erase(m_vPcm.begin(), m_vPcm.begin() + (ptrdiff_t)(m_Read * 2));
	m_Read = 0;
	m_vPcm.insert(m_vPcm.end(), aPcm, aPcm + (size_t)Frames * 2);
	// Do not fall further and further behind after a connection hiccup.
	if(m_vPcm.size() / 2 > MAX_BUFFER_FRAMES)
		m_vPcm.erase(m_vPcm.begin(), m_vPcm.end() - (ptrdiff_t)(BUFFER_FRAMES * 2));
}

void CSaguasMusic::ResetPlayback()
{
	if(m_pDecoder != nullptr)
		opus_decoder_destroy(m_pDecoder);
	m_pDecoder = nullptr;
	m_AudioLogged = false;
	std::lock_guard<std::mutex> Lock(m_PlaybackMutex);
	m_vPcm.clear();
	m_Read = 0;
	m_Fraction = 0.0;
	m_Buffering = true;
}

void CSaguasMusic::MixMusic(short *pFinalOut, unsigned Frames, int Rate)
{
	const float Gain = m_Volume.load(std::memory_order_relaxed) / 100.0f;
	const double Step = (double)SAMPLE_RATE / (double)Rate;

	std::lock_guard<std::mutex> Lock(m_PlaybackMutex);
	const size_t Available = m_vPcm.size() / 2;
	if(m_Buffering && Available - m_Read < BUFFER_FRAMES)
		return;
	m_Buffering = false;
	for(unsigned i = 0; i < Frames; i++)
	{
		if(m_Read + 1 >= Available)
		{
			m_Buffering = true;
			break;
		}
		for(int Channel = 0; Channel < 2; Channel++)
		{
			const float A = m_vPcm[m_Read * 2 + Channel];
			const float B = m_vPcm[(m_Read + 1) * 2 + Channel];
			short &Out = pFinalOut[i * 2 + Channel];
			Out = (short)std::clamp((int)Out + (int)lroundf((A + (B - A) * (float)m_Fraction) * Gain), -32768, 32767);
		}
		m_Fraction += Step;
		const size_t Advance = (size_t)m_Fraction;
		m_Fraction -= (double)Advance;
		m_Read = std::min(m_Read + Advance, Available);
	}
}

void CSaguasMusic::CaptureMain()
{
	CSaguasAppAudio Audio;
	OpusEncoder *pEncoder = nullptr;
	std::vector<int16_t> vSamples;
	std::string AppId;
	unsigned long ProcessId = 0;
	int64_t NextSearch = 0;

	const auto StopRecording = [&]() {
		Audio.Close();
		vSamples.clear();
		if(pEncoder != nullptr)
			opus_encoder_destroy(pEncoder);
		pEncoder = nullptr;
	};

	while(!m_Stop.load())
	{
		if(!IsSharing() || !m_Connected.load())
		{
			StopRecording();
			ProcessId = 0;
			NextSearch = 0;
			m_ShareState.store((int)(IsSharing() ? EShareState::READY : EShareState::OFF));
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			continue;
		}

		// The music app can change, restart or move its sound to another process.
		if(time_get() >= NextSearch)
		{
			NextSearch = time_get() + time_freq() * 2;
			const CSaguasMedia::SNowPlaying Playing = GameClient()->m_SaguasMedia.NowPlaying();
			const unsigned long Found = Playing.m_Playing ? Audio.FindProcess(Playing.m_aAppId) : 0;
			if(Found != ProcessId || AppId != Playing.m_aAppId)
			{
				StopRecording();
				ProcessId = Found;
				AppId = Playing.m_aAppId;
			}
			if(ProcessId == 0)
				m_ShareState.store((int)(Playing.m_Playing ? EShareState::NO_APP : EShareState::READY));
		}

		if(ProcessId == 0 || m_NumListeners.load() == 0)
		{
			StopRecording();
			if(ProcessId != 0)
				m_ShareState.store((int)EShareState::READY);
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			continue;
		}

		if(pEncoder == nullptr)
		{
			int Error = 0;
			pEncoder = opus_encoder_create(SAMPLE_RATE, 2, OPUS_APPLICATION_AUDIO, &Error);
			if(pEncoder == nullptr || !Audio.Open(ProcessId))
			{
				StopRecording();
				m_ShareState.store((int)EShareState::UNSUPPORTED);
				for(int i = 0; i < 50 && !m_Stop.load() && IsSharing(); i++)
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
				continue;
			}
			opus_encoder_ctl(pEncoder, OPUS_SET_BITRATE(BITRATE));
			log_info("saguas/music", "sharing music");
			m_ShareState.store((int)EShareState::SENDING);
		}

		if(!Audio.Read(vSamples, 50))
		{
			StopRecording();
			NextSearch = 0;
			continue;
		}
		size_t Used = 0;
		while(vSamples.size() - Used >= (size_t)FRAME_SAMPLES * 2)
		{
			unsigned char aPacket[4000];
			const int Size = opus_encode(pEncoder, &vSamples[Used], FRAME_SAMPLES, aPacket, sizeof(aPacket));
			Used += (size_t)FRAME_SAMPLES * 2;
			std::lock_guard<std::mutex> Lock(m_Mutex);
			if(Size > 0 && m_vOutgoing.size() < 32)
				m_vOutgoing.emplace_back((const char *)aPacket, (size_t)Size);
		}
		vSamples.erase(vSamples.begin(), vSamples.begin() + (ptrdiff_t)Used);
	}
	StopRecording();
}
