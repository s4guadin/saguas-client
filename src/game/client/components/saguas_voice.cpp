#include "saguas_voice.h"

#include "menus_style.h"
#include "saguas_focus.h"

#include <base/log.h>
#include <base/mem.h>
#include <base/secure.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/input.h>
#include <engine/keys.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <generated/protocol.h>

#include <game/client/components/binds.h>
#include <game/client/components/chat.h>
#include <game/client/components/console.h>
#include <game/client/components/key_binder.h>
#include <game/client/components/menus.h>
#include <game/client/components/scoreboard.h>
#include <game/client/gameclient.h>
#include <game/client/lineinput.h>
#include <game/client/render.h>
#include <game/client/ui.h>
#include <game/localization.h>

#include <SDL.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

extern "C" {
#include <opus.h>
}

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <utility>
#include <vector>

#if defined(_WIN32)
using VoiceSocket = SOCKET;
static constexpr VoiceSocket INVALID_VOICE_SOCKET = INVALID_SOCKET;
#else
using VoiceSocket = int;
static constexpr VoiceSocket INVALID_VOICE_SOCKET = -1;
#endif

namespace
{
	// Icons of the bundled Font Awesome font that have no FontIcon constant.
	constexpr const char *ICON_MICROPHONE = "\uF130";
	constexpr const char *ICON_MICROPHONE_SLASH = "\uF131";
	constexpr const char *ICON_USER = "\uF007";

	constexpr const char *VOICE_TOPIC_PREFIX = "saguas/v1/voice/";
	constexpr int MQTT_KEEPALIVE_SECONDS = 45;
	constexpr int64_t PING_INTERVAL_SECONDS = 20;
	constexpr int64_t PRESENCE_INTERVAL_SECONDS = 2;
	constexpr int64_t PEER_TIMEOUT_SECONDS = 12;
	constexpr int VOICE_SAMPLE_RATE = 48000;
	constexpr int VOICE_FRAME_SAMPLES = 960; // 20 ms at 48 kHz
	constexpr int VOICE_FRAME_BYTES = VOICE_FRAME_SAMPLES * (int)sizeof(int16_t);
	constexpr int OPUS_BITRATE = 24000;
	constexpr size_t MQTT_MAX_PACKET_SIZE = 64 * 1024;
	constexpr size_t MAX_OUT_BUFFER = 128 * 1024;

	struct SBroker
	{
		const char *m_pHost;
		const char *m_pPort;
	};

	constexpr SBroker PUBLIC_BROKERS[] = {
		{"broker.hivemq.com", "1883"},
		{"test.mosquitto.org", "1883"},
		// Last: it drops everything above about 10 messages per second, voice sends 50.
		{"broker.emqx.io", "1883"},
	};
	constexpr int NUM_PUBLIC_BROKERS = (int)std::size(PUBLIC_BROKERS);

	enum class EExtractResult
	{
		INCOMPLETE,
		OK,
		ERROR,
	};

	ColorRGBA WithAlpha(const ColorRGBA &Color, float Alpha)
	{
		return ColorRGBA(Color.r, Color.g, Color.b, Color.a * Alpha);
	}

	void SetSocketNonBlocking(VoiceSocket Socket, bool NonBlocking)
	{
#if defined(_WIN32)
		u_long Mode = NonBlocking ? 1 : 0;
		ioctlsocket(Socket, FIONBIO, &Mode);
#else
		const int Flags = fcntl(Socket, F_GETFL, 0);
		if(Flags < 0)
			return;
		fcntl(Socket, F_SETFL, NonBlocking ? (Flags | O_NONBLOCK) : (Flags & ~O_NONBLOCK));
#endif
	}

	void CloseVoiceSocket(VoiceSocket Socket)
	{
#if defined(_WIN32)
		closesocket(Socket);
#else
		close(Socket);
#endif
	}

	bool SocketWouldBlock()
	{
#if defined(_WIN32)
		const int Error = WSAGetLastError();
		return Error == WSAEWOULDBLOCK || Error == WSAEINPROGRESS;
#else
		return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS;
#endif
	}

	bool ConnectInProgress()
	{
#if defined(_WIN32)
		const int Error = WSAGetLastError();
		return Error == WSAEWOULDBLOCK || Error == WSAEINPROGRESS;
#else
		return errno == EINPROGRESS;
#endif
	}

	VoiceSocket ConnectTcpSocket(const char *pHost, const char *pPort)
	{
		addrinfo Hints{};
		Hints.ai_family = AF_UNSPEC;
		Hints.ai_socktype = SOCK_STREAM;
		Hints.ai_protocol = IPPROTO_TCP;

		addrinfo *pResult = nullptr;
		if(getaddrinfo(pHost, pPort, &Hints, &pResult) != 0)
			return INVALID_VOICE_SOCKET;

		VoiceSocket Socket = INVALID_VOICE_SOCKET;
		for(addrinfo *pEntry = pResult; pEntry != nullptr; pEntry = pEntry->ai_next)
		{
			Socket = socket(pEntry->ai_family, pEntry->ai_socktype, pEntry->ai_protocol);
			if(Socket == INVALID_VOICE_SOCKET)
				continue;

			SetSocketNonBlocking(Socket, true);
			const int Result = connect(Socket, pEntry->ai_addr, (int)pEntry->ai_addrlen);
			bool Connected = Result == 0;
			if(!Connected && ConnectInProgress())
			{
				fd_set WriteSet;
				FD_ZERO(&WriteSet);
				FD_SET(Socket, &WriteSet);
				timeval Timeout{1, 200000};
#if defined(_WIN32)
				const int Selected = select(0, nullptr, &WriteSet, nullptr, &Timeout);
#else
				const int Selected = select(Socket + 1, nullptr, &WriteSet, nullptr, &Timeout);
#endif
				if(Selected > 0)
				{
					int Error = 0;
#if defined(_WIN32)
					int Length = sizeof(Error);
#else
					socklen_t Length = sizeof(Error);
#endif
					if(getsockopt(Socket, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length) == 0 && Error == 0)
						Connected = true;
				}
			}

			if(Connected)
				break;

			CloseVoiceSocket(Socket);
			Socket = INVALID_VOICE_SOCKET;
		}

		freeaddrinfo(pResult);
		return Socket;
	}

	bool FlushVoiceSocket(VoiceSocket Socket, std::string &OutBuf)
	{
		while(!OutBuf.empty())
		{
			const size_t Chunk = std::min<size_t>(OutBuf.size(), 1 << 15);
#if defined(_WIN32)
			const int Sent = send(Socket, OutBuf.data(), (int)Chunk, 0);
#else
			const int Sent = send(Socket, OutBuf.data(), (int)Chunk, MSG_NOSIGNAL);
#endif
			if(Sent > 0)
			{
				OutBuf.erase(0, (size_t)Sent);
				continue;
			}
			if(Sent < 0 && SocketWouldBlock())
				return true;
			return false;
		}
		return true;
	}

	void AppendVarint(std::string &Out, size_t Value)
	{
		do
		{
			unsigned char Byte = (unsigned char)(Value % 128);
			Value /= 128;
			if(Value > 0)
				Byte |= 0x80;
			Out.push_back((char)Byte);
		} while(Value > 0);
	}

	void AppendU16(std::string &Out, unsigned Value)
	{
		Out.push_back((char)((Value >> 8) & 0xFF));
		Out.push_back((char)(Value & 0xFF));
	}

	void AppendString(std::string &Out, const std::string &Value)
	{
		AppendU16(Out, (unsigned)Value.size());
		Out += Value;
	}

	std::string MakeConnectPacket(const char *pClientId)
	{
		std::string Body;
		AppendString(Body, "MQTT");
		Body.push_back(4); // protocol level 3.1.1
		Body.push_back(2); // clean session
		AppendU16(Body, MQTT_KEEPALIVE_SECONDS);
		AppendString(Body, pClientId);

		std::string Packet;
		Packet.push_back((char)0x10);
		AppendVarint(Packet, Body.size());
		Packet += Body;
		return Packet;
	}

	std::string MakeSubscribePacket(unsigned short PacketId, const std::vector<std::string> &Topics)
	{
		std::string Body;
		AppendU16(Body, PacketId);
		for(const std::string &Topic : Topics)
		{
			AppendString(Body, Topic);
			Body.push_back(0); // QoS 0
		}

		std::string Packet;
		Packet.push_back((char)0x82);
		AppendVarint(Packet, Body.size());
		Packet += Body;
		return Packet;
	}

	std::string MakePublishPacket(const std::string &Topic, const char *pPayload, size_t PayloadSize)
	{
		std::string Body;
		AppendString(Body, Topic);
		Body.append(pPayload, PayloadSize);

		std::string Packet;
		Packet.push_back((char)0x30);
		AppendVarint(Packet, Body.size());
		Packet += Body;
		return Packet;
	}

	std::string MakePingReqPacket()
	{
		return std::string("\xC0\x00", 2);
	}

	EExtractResult ExtractPacket(std::string &Buffer, unsigned char &Header, std::string &Body)
	{
		if(Buffer.size() < 2)
			return EExtractResult::INCOMPLETE;

		size_t Multiplier = 1;
		size_t Remaining = 0;
		size_t Index = 1;
		while(true)
		{
			if(Index >= Buffer.size())
				return EExtractResult::INCOMPLETE;
			const unsigned char Byte = (unsigned char)Buffer[Index++];
			Remaining += (size_t)(Byte & 0x7F) * Multiplier;
			if(!(Byte & 0x80))
				break;
			Multiplier *= 128;
			if(Multiplier > 128 * 128 * 128)
				return EExtractResult::ERROR;
		}
		if(Remaining > MQTT_MAX_PACKET_SIZE)
			return EExtractResult::ERROR;
		if(Buffer.size() < Index + Remaining)
			return EExtractResult::INCOMPLETE;

		Header = (unsigned char)Buffer[0];
		Body.assign(Buffer, Index, Remaining);
		Buffer.erase(0, Index + Remaining);
		return EExtractResult::OK;
	}

	void NormalizeRoom(const char *pIn, char *pOut, size_t OutSize)
	{
		if(OutSize == 0)
			return;
		pOut[0] = '\0';
		if(pIn == nullptr)
			return;
		size_t Out = 0;
		for(const char *p = pIn; *p != '\0' && Out + 1 < OutSize; p++)
		{
			const unsigned char C = (unsigned char)*p;
			char Mapped;
			if((C >= '0' && C <= '9') || (C >= 'a' && C <= 'z') || C == '_' || C == '-')
				Mapped = (char)C;
			else if(C >= 'A' && C <= 'Z')
				Mapped = (char)(C - 'A' + 'a');
			else
				Mapped = '_';
			if(Mapped == '_' && Out > 0 && pOut[Out - 1] == '_')
				continue;
			pOut[Out++] = Mapped;
		}
		while(Out > 0 && pOut[Out - 1] == '_')
			Out--;
		pOut[Out] = '\0';
	}

	std::string SanitizeVoiceName(const char *pName)
	{
		if(pName == nullptr || pName[0] == '\0')
			return "";
		if(!str_utf8_check(pName))
			return "";
		char aBuf[48];
		str_copy(aBuf, pName, sizeof(aBuf));
		str_utf8_fix_truncation(aBuf);
		for(char *p = aBuf; *p != '\0'; p++)
		{
			const unsigned char C = (unsigned char)*p;
			if(C < 0x20 || C == 0x7F)
				*p = ' ';
		}
		str_utf8_trim_right(aBuf);
		return std::string(aBuf);
	}
} // namespace

CSaguasVoice::CSaguasVoice()
{
	for(auto &Slot : m_aSlots)
	{
		Slot.m_Pcm.reserve(VOICE_SAMPLE_RATE / 2);
	}
}

CSaguasVoice::~CSaguasVoice()
{
	if(m_pBoundSound != nullptr)
	{
		m_pBoundSound->SetVoiceAudio(nullptr);
		m_pBoundSound = nullptr;
	}
	StopWorker();
	CloseCapture();
}

void CSaguasVoice::EnsureInitialized()
{
	if(m_Initialized)
		return;
	m_Initialized = true;

	unsigned char aRandom[5];
	secure_random_fill(aRandom, sizeof(aRandom));
	static const char HEX[] = "0123456789abcdef";
	char aHex[11];
	for(int i = 0; i < 5; i++)
	{
		aHex[i * 2] = HEX[(aRandom[i] >> 4) & 0xF];
		aHex[i * 2 + 1] = HEX[aRandom[i] & 0xF];
	}
	aHex[10] = '\0';
	str_format(m_aClientId, sizeof(m_aClientId), "sgv%s", aHex);

	m_pBoundSound = Sound();
	if(m_pBoundSound != nullptr)
		m_pBoundSound->SetVoiceAudio(this);

	StartWorker();
}

void CSaguasVoice::OnShutdown()
{
	if(m_pBoundSound != nullptr)
	{
		m_pBoundSound->SetVoiceAudio(nullptr);
		m_pBoundSound = nullptr;
	}
	StopWorker();
	CloseCapture();
}

void CSaguasVoice::StartWorker()
{
	if(m_Thread.joinable())
		return;
	m_Stop.store(false, std::memory_order_relaxed);
	m_Thread = std::thread(&CSaguasVoice::WorkerMain, this);
}

void CSaguasVoice::StopWorker()
{
	m_Stop.store(true, std::memory_order_relaxed);
	m_Enabled.store(false, std::memory_order_relaxed);
	if(m_Thread.joinable())
		m_Thread.join();
	m_Transmitting.store(false, std::memory_order_relaxed);
	m_Status.store((int)EStatus::DISABLED, std::memory_order_relaxed);
}

void CSaguasVoice::OpenCapture()
{
	if(SDL_InitSubSystem(SDL_INIT_AUDIO) < 0)
	{
		m_CaptureReady.store(false, std::memory_order_relaxed);
		return;
	}

	SDL_AudioSpec Want{};
	Want.freq = VOICE_SAMPLE_RATE;
	Want.format = AUDIO_S16SYS;
	Want.channels = 1;
	Want.samples = VOICE_FRAME_SAMPLES;
	Want.callback = CaptureCallback;
	Want.userdata = this;

	SDL_AudioSpec Have{};
	const SDL_AudioDeviceID Device = SDL_OpenAudioDevice(nullptr, 1, &Want, &Have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
	if(Device == 0)
	{
		if(!m_CaptureWarned)
		{
			m_CaptureWarned = true;
			log_warn("saguas/voice", "capture device unavailable: %s", SDL_GetError());
		}
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		m_CaptureReady.store(false, std::memory_order_relaxed);
		return;
	}

	m_CaptureWarned = false;
	m_CaptureDevice = Device;
	m_CaptureRate.store(Have.freq > 0 ? Have.freq : VOICE_SAMPLE_RATE, std::memory_order_relaxed);
	m_CaptureGeneration.fetch_add(1, std::memory_order_relaxed);
	SDL_PauseAudioDevice(Device, 0);
	m_CaptureReady.store(true, std::memory_order_relaxed);
	log_info("saguas/voice", "capture started at %d Hz", Have.freq);
}

void CSaguasVoice::CloseCapture()
{
	if(m_CaptureDevice != 0)
	{
		SDL_PauseAudioDevice(m_CaptureDevice, 1);
		SDL_CloseAudioDevice(m_CaptureDevice);
		m_CaptureDevice = 0;
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		m_CaptureGeneration.fetch_add(1, std::memory_order_relaxed);
	}
	m_CaptureReady.store(false, std::memory_order_relaxed);
	std::lock_guard<std::mutex> Lock(m_CaptureMutex);
	m_CaptureBuf.clear();
}

void SDLCALL CSaguasVoice::CaptureCallback(void *pUser, Uint8 *pStream, int Len)
{
	CSaguasVoice *pSelf = static_cast<CSaguasVoice *>(pUser);
	if(pSelf == nullptr || pStream == nullptr || Len <= 0)
		return;
	pSelf->PushCapture((const int16_t *)pStream, (size_t)Len / sizeof(int16_t));
}

void CSaguasVoice::PushCapture(const int16_t *pSamples, size_t NumSamples)
{
	if(NumSamples == 0)
		return;
	std::lock_guard<std::mutex> Lock(m_CaptureMutex);
	const size_t Limit = (size_t)VOICE_SAMPLE_RATE * 2;
	if(m_CaptureBuf.size() + NumSamples > Limit)
	{
		const size_t Drop = m_CaptureBuf.size() + NumSamples - Limit;
		if(Drop >= m_CaptureBuf.size())
			m_CaptureBuf.clear();
		else
			m_CaptureBuf.erase(m_CaptureBuf.begin(), m_CaptureBuf.begin() + (ptrdiff_t)Drop);
	}
	m_CaptureBuf.insert(m_CaptureBuf.end(), pSamples, pSamples + NumSamples);
}

CSaguasVoice::SWanted CSaguasVoice::GetWanted() const
{
	std::lock_guard<std::mutex> Lock(m_ConfigMutex);
	return m_Wanted;
}

bool CSaguasVoice::WantedStillCurrent(const std::string &Room, const std::string &Host, const std::string &Port, bool CustomBroker) const
{
	if(!m_Enabled.load(std::memory_order_relaxed))
		return false;
	std::lock_guard<std::mutex> Lock(m_ConfigMutex);
	if(m_Wanted.m_Room != Room)
		return false;
	if(m_Wanted.m_Broker.empty())
		return !CustomBroker;
	return CustomBroker && m_Wanted.m_Broker == Host && std::to_string(m_Wanted.m_Port) == Port;
}

void CSaguasVoice::OnUpdate()
{
	EnsureInitialized();

	char aNormalizedRoom[25];
	NormalizeRoom(g_Config.m_SgVoiceRoom, aNormalizedRoom, sizeof(aNormalizedRoom));
	const int64_t TickNow = time_get();
	if(str_comp(aNormalizedRoom, m_aRoom) != 0)
	{
		str_copy(m_aRoom, aNormalizedRoom, sizeof(m_aRoom));
		m_LastRoomEdit = TickNow;
	}

	const bool Enabled = g_Config.m_SgVoiceEnable != 0;
	m_Enabled.store(Enabled, std::memory_order_relaxed);
	m_OutputVolume.store(std::clamp(g_Config.m_SgVoiceVolume, 0, 100), std::memory_order_relaxed);
	m_Gain.store(std::clamp(g_Config.m_SgVoiceGain, 25, 200), std::memory_order_relaxed);
	m_Threshold.store(std::clamp(g_Config.m_SgVoiceThreshold, 0, 100), std::memory_order_relaxed);
	m_OpenMic.store(g_Config.m_SgVoiceMode != 0, std::memory_order_relaxed);
	m_MicMuted.store(g_Config.m_SgVoiceMute != 0, std::memory_order_relaxed);
	m_TestTone.store(g_Config.m_SgVoiceTestTone != 0, std::memory_order_relaxed);

	std::string Name = SanitizeVoiceName(Client()->PlayerName());
	if(Name.empty())
		Name = "Player";

	std::string Broker;
	const char *pBrokerRaw = g_Config.m_SgVoiceBroker;
	if(pBrokerRaw != nullptr)
	{
		const size_t Len = strlen(pBrokerRaw);
		size_t Start = 0;
		size_t End = Len;
		while(Start < End && (unsigned char)pBrokerRaw[Start] <= ' ')
			Start++;
		while(End > Start && (unsigned char)pBrokerRaw[End - 1] <= ' ')
			End--;
		const size_t TrimLen = End - Start;
		if(TrimLen > 0 && TrimLen <= 64)
		{
			bool Valid = true;
			for(size_t i = Start; i < End; i++)
			{
				const unsigned char C = (unsigned char)pBrokerRaw[i];
				if(!((C >= '0' && C <= '9') || (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || C == '.' || C == '-' || C == '_'))
				{
					Valid = false;
					break;
				}
			}
			if(Valid)
				Broker.assign(pBrokerRaw + Start, TrimLen);
		}
	}

	const int Port = std::clamp(g_Config.m_SgVoicePort, 1, 65535);
	const bool RoomSettled = m_aRoom[0] == '\0' || TickNow - m_LastRoomEdit >= time_freq() / 2;
	{
		std::lock_guard<std::mutex> Lock(m_ConfigMutex);
		if(RoomSettled)
			m_Wanted.m_Room = m_aRoom;
		m_Wanted.m_Name = Name;
		m_Wanted.m_Broker = Broker;
		m_Wanted.m_Port = Port;
	}

	bool Allowed = Enabled && m_aRoom[0] != '\0' && g_Config.m_SgVoiceMute == 0;
	if(Allowed && g_Config.m_SgVoiceMode == 0)
	{
		const int Key = g_Config.m_SgVoiceKey;
		Allowed = Key != KEY_UNKNOWN && Input()->KeyIsPressed(Key);
		if(Allowed)
		{
			const int KeyModifierMask = CBinds::GetModifierMaskOfKey(Key);
			const int ModifierMask = CBinds::GetModifierMask(Input()) & ~KeyModifierMask;
			Allowed = ModifierMask == g_Config.m_SgVoiceKeyModifier;
		}
	}
	if(Allowed && (GameClient()->m_KeyBinder.IsActive() || GameClient()->m_Chat.IsActive() ||
			 GameClient()->m_GameConsole.IsActive() || CLineInput::GetActiveInput() != nullptr))
	{
		Allowed = false;
	}
	m_TransmitAllowed.store(Allowed, std::memory_order_relaxed);

	const bool WantCapture = Enabled && m_aRoom[0] != '\0' && g_Config.m_SgVoiceTestTone == 0;
	const int64_t Now = time_get();
	if(WantCapture && m_CaptureDevice == 0 && Now >= m_NextCaptureAttempt)
	{
		OpenCapture();
		m_NextCaptureAttempt = time_get() + time_freq() * 3;
	}
	else if(!WantCapture && m_CaptureDevice != 0)
	{
		CloseCapture();
	}
}

void CSaguasVoice::OnRender()
{
	if(g_Config.m_SgVoiceOverlay == 0)
		return;
	if(Status() != EStatus::CONNECTED)
		return;
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;
	if(GameClient()->m_SaguasFocus.HideSecondaryUi())
		return;
	if(GameClient()->m_Menus.IsActive() || GameClient()->m_GameConsole.IsActive() || GameClient()->m_Scoreboard.IsActive())
		return;

	struct SOverlayRow
	{
		const char *m_pName;
		const CTeeRenderInfo *m_pTee;
		bool m_Speaking;
		bool m_Self;
	};
	std::vector<SPeerView> vPeers;
	GetPeers(vPeers);
	// Show the people who are talking even if the room does not fit.
	std::stable_partition(vPeers.begin(), vPeers.end(), [](const SPeerView &Peer) { return Peer.m_Speaking; });

	const auto FindTee = [this](const char *pName) -> const CTeeRenderInfo * {
		for(const CNetObj_PlayerInfo *pInfo : GameClient()->m_Snap.m_apPlayerInfos)
		{
			if(pInfo == nullptr)
				continue;
			const auto &ClientData = GameClient()->m_aClients[pInfo->m_ClientId];
			if(SanitizeVoiceName(ClientData.m_aName) == pName)
				return &ClientData.m_RenderInfo;
		}
		return nullptr;
	};

	constexpr size_t MaxPeerRows = 7;
	const size_t NumPeerRows = std::min(vPeers.size(), MaxPeerRows);
	std::vector<SOverlayRow> vRows;
	vRows.push_back({Localize("You"), FindTee(SanitizeVoiceName(Client()->PlayerName()).c_str()), IsTransmitting(), true});
	for(size_t i = 0; i < NumPeerRows; i++)
		vRows.push_back({vPeers[i].m_aName, FindTee(vPeers[i].m_aName), vPeers[i].m_Speaking, false});

	char aFooter[96] = "";
	if(vPeers.empty())
		str_copy(aFooter, Localize("nobody else in the room"));
	else if(vPeers.size() > NumPeerRows)
		str_format(aFooter, sizeof(aFooter), Localize("+%d in the room"), (int)(vPeers.size() - NumPeerRows));

	const CScreenRect PreviousScreen = Graphics()->GetScreen();
	const CUIRect *pScreen = Ui()->Screen();
	Graphics()->MapScreenToSize(pScreen->w, pScreen->h);
	const ColorRGBA OldTextColor = TextRender()->GetTextColor();
	const ColorRGBA OldTextOutline = TextRender()->GetTextOutlineColor();
	TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.35f));

	constexpr float FontSize = 10.0f;
	constexpr float HeaderHeight = 20.0f;
	constexpr float RowHeight = 21.0f;
	constexpr float FooterHeight = 15.0f;
	constexpr float Padding = 6.0f;
	constexpr float AvatarSize = 17.0f;
	constexpr float StateWidth = 16.0f;

	char aCount[16];
	str_format(aCount, sizeof(aCount), "%d", (int)vPeers.size() + 1);

	// The width follows the names within limits. Longer names are cut.
	float ContentWidth = 18.0f + TextRender()->TextWidth(FontSize, RoomName()) + 24.0f;
	for(const SOverlayRow &Row : vRows)
		ContentWidth = std::max(ContentWidth, AvatarSize + 6.0f + TextRender()->TextWidth(FontSize, Row.m_pName) + 4.0f + StateWidth);
	if(aFooter[0] != '\0')
		ContentWidth = std::max(ContentWidth, TextRender()->TextWidth(8.5f, aFooter));

	CUIRect Panel;
	Panel.w = std::clamp(ContentWidth + 2.0f * Padding + 2.0f, 118.0f, 176.0f);
	Panel.h = HeaderHeight + 3.0f + (float)vRows.size() * RowHeight + (aFooter[0] != '\0' ? FooterHeight : 0.0f) + 3.0f;
	Panel.x = pScreen->x + pScreen->w - Panel.w - 8.0f;
	Panel.y = pScreen->y + 8.0f;

	const auto DrawLabel = [this](const CUIRect &Rect, const char *pText, float Size, int Align, const ColorRGBA &Color) {
		SLabelProperties Props;
		Props.m_MaxWidth = Rect.w;
		Props.m_EllipsisAtEnd = true;
		TextRender()->TextColor(Color);
		Ui()->DoLabel(&Rect, pText, Size, Align, Props);
	};
	const auto DrawIcon = [this](const CUIRect &Rect, const char *pIcon, float Size, const ColorRGBA &Color) {
		TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
		TextRender()->TextColor(Color);
		Ui()->DoLabel(&Rect, pIcon, Size, TEXTALIGN_MC);
		TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
	};

	MenuStyle::PanelBorder(Panel, WithAlpha(MenuStyle::Panel, 0.85f), 7.0f);
	Panel.Margin(1.0f, &Panel);

	CUIRect Header, Icon, Count;
	Panel.HSplitTop(HeaderHeight - 1.0f, &Header, &Panel);
	Header.Draw(WithAlpha(MenuStyle::SurfaceElevated, 0.9f), IGraphics::CORNER_T, 6.0f);
	Header.VMargin(Padding, &Header);
	Header.VSplitLeft(12.0f, &Icon, &Header);
	Header.VSplitLeft(6.0f, nullptr, &Header);
	Header.VSplitRight(18.0f, &Header, &Count);
	Header.VSplitRight(4.0f, &Header, nullptr);
	DrawIcon(Icon, ICON_MICROPHONE, 10.0f, MenuStyle::Success);
	DrawLabel(Header, RoomName(), FontSize, TEXTALIGN_ML, MenuStyle::Link);
	DrawLabel(Count, aCount, FontSize, TEXTALIGN_MR, MenuStyle::TextMuted);

	Panel.HSplitTop(3.0f, nullptr, &Panel);
	const float Time = Client()->GlobalTime();
	for(size_t i = 0; i < vRows.size(); i++)
	{
		const SOverlayRow &Row = vRows[i];
		CUIRect Line, Avatar, State;
		Panel.HSplitTop(RowHeight, &Line, &Panel);
		if(Row.m_Speaking)
		{
			CUIRect Highlight;
			Line.Margin(1.0f, &Highlight);
			Highlight.Draw(WithAlpha(MenuStyle::Accent, 0.28f), IGraphics::CORNER_ALL, 5.0f);
		}
		Line.VMargin(Padding, &Line);
		Line.VSplitLeft(AvatarSize, &Avatar, &Line);
		Line.VSplitLeft(6.0f, nullptr, &Line);
		Line.VSplitRight(StateWidth, &Line, &State);
		Line.VSplitRight(4.0f, &Line, nullptr);
		Avatar.HMargin((RowHeight - AvatarSize) / 2.0f, &Avatar);

		// Avatar: the tee if the player is on this server, with a green ring while talking.
		if(Row.m_Speaking)
		{
			CUIRect Ring;
			Avatar.Margin(-1.5f, &Ring);
			Ring.Draw(MenuStyle::Success, IGraphics::CORNER_ALL, Ring.w / 2.0f);
		}
		Avatar.Draw(WithAlpha(MenuStyle::SurfaceElevated, 1.0f), IGraphics::CORNER_ALL, AvatarSize / 2.0f);
		if(Row.m_pTee != nullptr && (Row.m_pTee->Valid() || Row.m_pTee->m_aSixup[g_Config.m_ClDummy].PartTexture(protocol7::SKINPART_BODY).IsValid()))
		{
			CTeeRenderInfo TeeInfo = *Row.m_pTee;
			TeeInfo.m_Size = AvatarSize * 1.2f;
			RenderTools()->RenderIdleTeeAtCenter(&TeeInfo, Avatar.Center(), Row.m_Speaking ? EMOTE_HAPPY : EMOTE_NORMAL);
		}
		else
		{
			DrawIcon(Avatar, ICON_USER, 8.5f, MenuStyle::TextMuted);
		}

		DrawLabel(Line, Row.m_pName, FontSize, TEXTALIGN_ML, Row.m_Speaking ? TextRender()->DefaultTextColor() : MenuStyle::TextSecondary);

		if(Row.m_Speaking)
		{
			constexpr float BarWidth = 2.0f;
			for(int Bar = 0; Bar < 3; Bar++)
			{
				CUIRect Level;
				Level.w = BarWidth;
				Level.h = 4.0f + 6.0f * std::abs(std::sin(Time * 7.0f + (float)Bar * 1.1f + (float)i));
				Level.x = State.x + State.w - (float)(3 - Bar) * (BarWidth + 1.5f);
				Level.y = State.y + (State.h - Level.h) / 2.0f;
				Level.Draw(MenuStyle::Success, IGraphics::CORNER_ALL, BarWidth / 2.0f);
			}
		}
		else if(Row.m_Self && g_Config.m_SgVoiceMute)
		{
			DrawIcon(State, ICON_MICROPHONE_SLASH, 10.0f, MenuStyle::Danger);
		}
	}

	if(aFooter[0] != '\0')
	{
		CUIRect Footer;
		Panel.HSplitTop(FooterHeight, &Footer, &Panel);
		Footer.VMargin(Padding, &Footer);
		DrawLabel(Footer, aFooter, 8.5f, TEXTALIGN_MC, MenuStyle::TextMuted);
	}

	TextRender()->TextColor(OldTextColor);
	TextRender()->TextOutlineColor(OldTextOutline);
	Graphics()->MapScreen(PreviousScreen);
}

void CSaguasVoice::GetPeers(std::vector<SPeerView> &Out) const
{
	Out.clear();
	std::lock_guard<std::mutex> Lock(m_RosterMutex);
	Out = m_Roster;
}

void CSaguasVoice::RebuildRoster(int64_t Now)
{
	const int64_t SpeakingWindow = time_freq() * 4 / 10;
	std::vector<SPeerView> Roster;
	Roster.reserve(m_Peers.size());
	for(const auto &Entry : m_Peers)
	{
		SPeerView View{};
		str_copy(View.m_aName, Entry.second.m_aName, sizeof(View.m_aName));
		View.m_Speaking = Entry.second.m_LastAudio > 0 && Now - Entry.second.m_LastAudio < SpeakingWindow;
		Roster.push_back(View);
	}
	std::sort(Roster.begin(), Roster.end(), [](const SPeerView &A, const SPeerView &B) { return str_comp(A.m_aName, B.m_aName) < 0; });
	std::lock_guard<std::mutex> Lock(m_RosterMutex);
	m_Roster.swap(Roster);
}

CSaguasVoice::SPeer *CSaguasVoice::FindOrCreatePeer(const std::string &Id, int64_t Now)
{
	(void)Now;
	auto It = m_Peers.find(Id);
	if(It != m_Peers.end())
		return &It->second;
	if((int)m_Peers.size() >= MAX_PEERS)
		return nullptr;

	int SlotIndex = -1;
	{
		std::lock_guard<std::mutex> Lock(m_AudioMutex);
		for(int i = 0; i < MAX_PEERS; i++)
		{
			if(!m_aSlots[i].m_Used)
			{
				SlotIndex = i;
				SPlaybackSlot &Slot = m_aSlots[i];
				Slot.m_Used = true;
				Slot.m_Pcm.clear();
				Slot.m_Read = 0;
				Slot.m_Frac = 0.0;
				Slot.m_Prebuffer = true;
				break;
			}
		}
	}
	if(SlotIndex < 0)
		return nullptr;

	SPeer Peer;
	Peer.m_Id = Id;
	str_copy(Peer.m_aName, Id.c_str(), sizeof(Peer.m_aName));
	Peer.m_Slot = SlotIndex;
	auto Result = m_Peers.emplace(Id, std::move(Peer));
	return &Result.first->second;
}

void CSaguasVoice::DestroyPeer(SPeer &Peer)
{
	if(Peer.m_pDecoder != nullptr)
	{
		opus_decoder_destroy(Peer.m_pDecoder);
		Peer.m_pDecoder = nullptr;
	}
	if(Peer.m_Slot >= 0)
	{
		std::lock_guard<std::mutex> Lock(m_AudioMutex);
		SPlaybackSlot &Slot = m_aSlots[Peer.m_Slot];
		Slot.m_Used = false;
		Slot.m_Pcm.clear();
		Slot.m_Read = 0;
		Slot.m_Frac = 0.0;
		Slot.m_Prebuffer = true;
		Peer.m_Slot = -1;
	}
}

void CSaguasVoice::ResetPeers()
{
	for(auto &Entry : m_Peers)
		DestroyPeer(Entry.second);
	m_Peers.clear();
	std::lock_guard<std::mutex> Lock(m_RosterMutex);
	m_Roster.clear();
}

void CSaguasVoice::ExpirePeers(int64_t Now)
{
	const int64_t Timeout = time_freq() * PEER_TIMEOUT_SECONDS;
	bool Changed = false;
	for(auto It = m_Peers.begin(); It != m_Peers.end();)
	{
		SPeer &Peer = It->second;
		const int64_t Last = std::max(Peer.m_LastPresence, Peer.m_LastAudio);
		if(Now - Last > Timeout)
		{
			DestroyPeer(Peer);
			It = m_Peers.erase(It);
			Changed = true;
		}
		else
		{
			++It;
		}
	}
	if(Changed)
		RebuildRoster(Now);
}

void CSaguasVoice::HandlePresence(const std::string &Sender, const char *pData, size_t Size, int64_t Now)
{
	char aRaw[64];
	const size_t Copy = std::min(Size, sizeof(aRaw) - 1);
	mem_copy(aRaw, pData, Copy);
	aRaw[Copy] = '\0';
	if(!str_utf8_check(aRaw))
		return;
	str_utf8_fix_truncation(aRaw);
	for(char *p = aRaw; *p != '\0'; p++)
	{
		const unsigned char C = (unsigned char)*p;
		if(C < 0x20 || C == 0x7F)
			*p = ' ';
	}
	str_utf8_trim_right(aRaw);
	if(aRaw[0] == '\0')
		return;

	SPeer *pPeer = FindOrCreatePeer(Sender, Now);
	if(pPeer == nullptr)
		return;
	if(str_comp(pPeer->m_aName, aRaw) != 0)
	{
		str_copy(pPeer->m_aName, aRaw, sizeof(pPeer->m_aName));
		RebuildRoster(Now);
	}
	pPeer->m_LastPresence = Now;
}

void CSaguasVoice::HandleAudio(const std::string &Sender, const char *pData, size_t Size, int64_t Now)
{
	if(Size == 0 || Size > 1275)
		return;
	SPeer *pPeer = FindOrCreatePeer(Sender, Now);
	if(pPeer == nullptr)
		return;
	if(pPeer->m_pDecoder == nullptr)
	{
		int Error = 0;
		pPeer->m_pDecoder = opus_decoder_create(VOICE_SAMPLE_RATE, 1, &Error);
		if(pPeer->m_pDecoder == nullptr || Error != 0)
		{
			if(pPeer->m_pDecoder != nullptr)
			{
				opus_decoder_destroy(pPeer->m_pDecoder);
				pPeer->m_pDecoder = nullptr;
			}
			return;
		}
	}

	int16_t aPcm[5760];
	const int Frames = opus_decode(pPeer->m_pDecoder, (const unsigned char *)pData, (opus_int32)Size, (opus_int16 *)aPcm, (int)std::size(aPcm), 0);
	if(Frames <= 0)
		return;
	if(!pPeer->m_FirstAudioLogged)
	{
		pPeer->m_FirstAudioLogged = true;
		log_info("saguas/voice", "receiving voice from '%s' (%d samples)", pPeer->m_aName, Frames);
	}
	pPeer->m_LastAudio = Now;
	if(pPeer->m_Slot >= 0)
	{
		std::lock_guard<std::mutex> Lock(m_AudioMutex);
		SPlaybackSlot &Slot = m_aSlots[pPeer->m_Slot];
		if(Slot.m_Used)
		{
			Slot.m_Pcm.insert(Slot.m_Pcm.end(), aPcm, aPcm + Frames);
			const size_t Available = Slot.m_Pcm.size() - Slot.m_Read;
			if(Available > (size_t)VOICE_SAMPLE_RATE)
			{
				// Keep latency bounded: drop the oldest samples beyond half a second.
				const size_t Drop = Available - (size_t)VOICE_SAMPLE_RATE / 2;
				Slot.m_Read += Drop;
			}
		}
	}
}

void CSaguasVoice::MixVoice(short *pFinalOut, unsigned Frames, int Rate)
{
	if(pFinalOut == nullptr || Frames == 0 || Rate <= 0)
		return;
	// The sound engine has a single hook for extra audio.
	GameClient()->m_SaguasMusic.MixMusic(pFinalOut, Frames, Rate);
	const int Volume = m_OutputVolume.load(std::memory_order_relaxed);
	if(Volume <= 0)
		return;
	const float Gain = ((float)Volume / 100.0f) * 0.9f;
	const double Step = (double)VOICE_SAMPLE_RATE / (double)Rate;
	const size_t PrebufferSamples = (size_t)VOICE_SAMPLE_RATE / 20; // 50 ms
	const size_t LowWater = (size_t)VOICE_SAMPLE_RATE / 100; // 10 ms

	std::lock_guard<std::mutex> Lock(m_AudioMutex);
	for(SPlaybackSlot &Slot : m_aSlots)
	{
		if(!Slot.m_Used || Slot.m_Pcm.empty())
			continue;
		if(Slot.m_Prebuffer)
		{
			if(Slot.m_Pcm.size() - Slot.m_Read < PrebufferSamples)
				continue;
			Slot.m_Prebuffer = false;
		}

		size_t Read = Slot.m_Read;
		double Frac = Slot.m_Frac;
		const size_t Size = Slot.m_Pcm.size();
		unsigned Out = 0;
		while(Out < Frames)
		{
			const size_t Index = Read + (size_t)Frac;
			if(Index + 1 >= Size)
				break;
			const float S0 = (float)Slot.m_Pcm[Index];
			const float S1 = (float)Slot.m_Pcm[Index + 1];
			const int Delta = (int)lroundf((S0 + (S1 - S0) * (float)Frac) * Gain);
			short *pOut = pFinalOut + (size_t)Out * 2;
			pOut[0] = (short)std::clamp<int>((int)pOut[0] + Delta, std::numeric_limits<short>::min(), std::numeric_limits<short>::max());
			pOut[1] = (short)std::clamp<int>((int)pOut[1] + Delta, std::numeric_limits<short>::min(), std::numeric_limits<short>::max());
			Out++;
			Frac += Step;
			const size_t Advance = (size_t)Frac;
			Frac -= (double)Advance;
			Read += Advance;
		}
		Slot.m_Read = Read;
		Slot.m_Frac = Frac;
		if(Slot.m_Read > 4096)
		{
			Slot.m_Pcm.erase(Slot.m_Pcm.begin(), Slot.m_Pcm.begin() + (ptrdiff_t)Slot.m_Read);
			Slot.m_Read = 0;
		}
		if(Slot.m_Pcm.size() - Slot.m_Read < LowWater)
			Slot.m_Prebuffer = true;
	}
}

void CSaguasVoice::WorkerMain()
{
	while(!m_Stop.load(std::memory_order_relaxed))
	{
		if(!m_Enabled.load(std::memory_order_relaxed))
		{
			m_Status.store((int)EStatus::DISABLED, std::memory_order_relaxed);
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			continue;
		}

		SWanted Wanted = GetWanted();
		if(Wanted.m_Room.empty())
		{
			m_Status.store((int)EStatus::NO_ROOM, std::memory_order_relaxed);
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			continue;
		}

		const bool CustomBroker = !Wanted.m_Broker.empty();
		std::string Host;
		std::string Port;
		if(CustomBroker)
		{
			Host = Wanted.m_Broker;
			Port = std::to_string(Wanted.m_Port);
		}
		else
		{
			const SBroker &Broker = PUBLIC_BROKERS[m_BrokerIndex % NUM_PUBLIC_BROKERS];
			Host = Broker.m_pHost;
			Port = Broker.m_pPort;
		}

		m_Status.store((int)EStatus::CONNECTING, std::memory_order_relaxed);
		const bool Connected = RunConnection(Host, Port, Wanted.m_Room, Wanted.m_Name, CustomBroker);
		m_InputLevel.store(0, std::memory_order_relaxed);

		// Everyone must meet on the same broker: go back to the first one after a
		// working connection (room change, drop) and try the next one only when
		// this one could not be reached.
		if(!CustomBroker)
			m_BrokerIndex = Connected ? 0 : (m_BrokerIndex + 1) % NUM_PUBLIC_BROKERS;

		for(int i = 0; i < 20 && !m_Stop.load(std::memory_order_relaxed) && m_Enabled.load(std::memory_order_relaxed); i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
	m_Status.store((int)EStatus::DISABLED, std::memory_order_relaxed);
}

bool CSaguasVoice::RunConnection(const std::string &Host, const std::string &Port, const std::string &Room, const std::string &OwnName, bool CustomBroker)
{
	const VoiceSocket Socket = ConnectTcpSocket(Host.c_str(), Port.c_str());
	if(Socket == INVALID_VOICE_SOCKET)
		return false;

	const int64_t Freq = time_freq();
	std::string OutBuf;
	std::string InBuf;
	std::string PresencePayload = SanitizeVoiceName(OwnName.c_str());
	if(PresencePayload.empty())
		PresencePayload = "Player";

	const std::string AudioPrefix = std::string(VOICE_TOPIC_PREFIX) + "audio/" + Room + "/";
	const std::string PresencePrefix = std::string(VOICE_TOPIC_PREFIX) + "presence/" + Room + "/";
	const std::string AudioTopic = AudioPrefix + m_aClientId;
	const std::string PresenceTopic = PresencePrefix + m_aClientId;
	const std::string AudioFilter = AudioPrefix + "+";
	const std::string PresenceFilter = PresencePrefix + "+";

	const auto QueuePacket = [&](std::string Packet) {
		if(OutBuf.size() + Packet.size() <= MAX_OUT_BUFFER)
			OutBuf += Packet;
	};

	QueuePacket(MakeConnectPacket(m_aClientId));

	int OpusError = 0;
	OpusEncoder *pEncoder = opus_encoder_create(VOICE_SAMPLE_RATE, 1, OPUS_APPLICATION_VOIP, &OpusError);
	if(pEncoder == nullptr || OpusError != 0)
	{
		log_warn("saguas/voice", "failed to create opus encoder (%d)", OpusError);
		if(pEncoder != nullptr)
			opus_encoder_destroy(pEncoder);
		CloseVoiceSocket(Socket);
		return false;
	}
	opus_encoder_ctl(pEncoder, OPUS_SET_BITRATE(OPUS_BITRATE));
	opus_encoder_ctl(pEncoder, OPUS_SET_COMPLEXITY(5));
	opus_encoder_ctl(pEncoder, OPUS_SET_INBAND_FEC(1));
	opus_encoder_ctl(pEncoder, OPUS_SET_PACKET_LOSS_PERC(8));

	SDL_AudioStream *pCaptureStream = nullptr;
	uint32_t CaptureGenerationSeen = m_CaptureGeneration.load(std::memory_order_relaxed);
	int CaptureRateSeen = m_CaptureRate.load(std::memory_order_relaxed);
	std::vector<int16_t> PendingPcm;
	std::vector<int16_t> RawSamples;
	std::vector<int16_t> StreamChunk;
	double TonePhase = 0.0;
	int64_t NextTone = 0;

	bool ConnAcked = false;
	bool LinkAlive = true;
	int64_t HandshakeDeadline = time_get() + Freq * 5;
	int64_t LastPing = time_get();
	int64_t LastPresence = 0;
	int64_t LastExpire = 0;
	int64_t LastRoster = 0;
	int64_t LastNameCheck = 0;
	int64_t LastTx = 0;
	bool TxActive = false;
	int TxHangover = 0;

	const auto EmitFrame = [&](const int16_t *pPcm) {
		const float Gain = (float)m_Gain.load(std::memory_order_relaxed) / 100.0f;
		short aFrame[VOICE_FRAME_SAMPLES];
		int64_t Sum = 0;
		for(int i = 0; i < VOICE_FRAME_SAMPLES; i++)
		{
			int Value = (int)lroundf((float)pPcm[i] * Gain);
			Value = std::clamp(Value, -32768, 32767);
			aFrame[i] = (short)Value;
			Sum += (int64_t)Value * Value;
		}
		// Measured before the mute and key checks, for the level meter in the settings.
		m_InputLevel.store((int)(sqrtf((float)Sum / (float)VOICE_FRAME_SAMPLES) / 32768.0f * 1000.0f), std::memory_order_relaxed);
		if(m_MicMuted.load(std::memory_order_relaxed) || !m_TransmitAllowed.load(std::memory_order_relaxed))
		{
			TxHangover = 0;
			return;
		}

		bool Transmit = false;
		if(!m_OpenMic.load(std::memory_order_relaxed))
		{
			Transmit = true;
		}
		else
		{
			const float RmsPct = sqrtf((float)Sum / (float)VOICE_FRAME_SAMPLES) / 32768.0f * 100.0f;
			if(RmsPct >= (float)m_Threshold.load(std::memory_order_relaxed))
				TxHangover = 12;
			else if(TxHangover > 0)
				TxHangover--;
			Transmit = TxHangover > 0;
		}
		if(!Transmit)
			return;

		unsigned char aPacket[512];
		const int Bytes = opus_encode(pEncoder, (const opus_int16 *)aFrame, VOICE_FRAME_SAMPLES, aPacket, (opus_int32)sizeof(aPacket));
		if(Bytes <= 0)
			return;
		QueuePacket(MakePublishPacket(AudioTopic, (const char *)aPacket, (size_t)Bytes));
		LastTx = time_get();
		TxActive = true;
	};

	const auto Push48k = [&](const int16_t *pSamples, size_t Count) {
		if(Count == 0)
			return;
		PendingPcm.insert(PendingPcm.end(), pSamples, pSamples + Count);
		size_t Offset = 0;
		while(PendingPcm.size() - Offset >= (size_t)VOICE_FRAME_SAMPLES)
		{
			EmitFrame(&PendingPcm[Offset]);
			Offset += VOICE_FRAME_SAMPLES;
		}
		if(Offset > 0)
			PendingPcm.erase(PendingPcm.begin(), PendingPcm.begin() + (ptrdiff_t)Offset);
		if(PendingPcm.size() > (size_t)VOICE_SAMPLE_RATE)
			PendingPcm.clear();
	};

	while(!m_Stop.load(std::memory_order_relaxed) && LinkAlive)
	{
		if(!WantedStillCurrent(Room, Host, Port, CustomBroker))
			break;

		fd_set ReadSet;
		fd_set WriteSet;
		FD_ZERO(&ReadSet);
		FD_SET(Socket, &ReadSet);
		FD_ZERO(&WriteSet);
		if(!OutBuf.empty())
			FD_SET(Socket, &WriteSet);
		timeval Timeout{0, 5000};
#if defined(_WIN32)
		const int Selected = select(0, &ReadSet, &WriteSet, nullptr, &Timeout);
#else
		const int Selected = select(Socket + 1, &ReadSet, &WriteSet, nullptr, &Timeout);
#endif
		if(Selected < 0)
		{
#if !defined(_WIN32)
			if(errno == EINTR)
				continue;
#endif
			break;
		}
		if(Selected > 0)
		{
			if(!OutBuf.empty() && FD_ISSET(Socket, &WriteSet))
			{
				if(!FlushVoiceSocket(Socket, OutBuf))
				{
					LinkAlive = false;
					break;
				}
			}
			if(FD_ISSET(Socket, &ReadSet))
			{
				char aRead[4096];
				for(;;)
				{
					const int Received = recv(Socket, aRead, sizeof(aRead), 0);
					if(Received > 0)
					{
						InBuf.append(aRead, (size_t)Received);
						if(InBuf.size() > 1024 * 1024)
						{
							LinkAlive = false;
							break;
						}
						if(Received < (int)sizeof(aRead))
							break;
					}
					else if(Received == 0)
					{
						LinkAlive = false;
						break;
					}
					else
					{
						if(SocketWouldBlock())
							break;
#if !defined(_WIN32)
						if(errno == EINTR)
							continue;
#endif
						LinkAlive = false;
						break;
					}
				}
				if(!LinkAlive)
					break;
			}
		}

		while(true)
		{
			unsigned char Header = 0;
			std::string Body;
			const EExtractResult Result = ExtractPacket(InBuf, Header, Body);
			if(Result == EExtractResult::INCOMPLETE)
				break;
			if(Result == EExtractResult::ERROR)
			{
				LinkAlive = false;
				break;
			}
			const unsigned char Type = Header & 0xF0;
			const int64_t Now = time_get();
			if(Type == 0x20) // CONNACK
			{
				if(Body.size() < 2 || Body[1] != 0)
				{
					LinkAlive = false;
					break;
				}
				if(!ConnAcked)
				{
					ConnAcked = true;
					std::vector<std::string> Filters;
					Filters.push_back(PresenceFilter);
					Filters.push_back(AudioFilter);
					QueuePacket(MakeSubscribePacket(1, Filters));
					QueuePacket(MakePublishPacket(PresenceTopic, PresencePayload.data(), PresencePayload.size()));
					LastPresence = Now;
					LastPing = Now;
					LastExpire = Now;
					LastRoster = Now;
					m_Status.store((int)EStatus::CONNECTED, std::memory_order_relaxed);
					log_info("saguas/voice", "connected to %s:%s, room '%s'", Host.c_str(), Port.c_str(), Room.c_str());
				}
			}
			else if(Type == 0x30) // PUBLISH
			{
				if(!ConnAcked || Body.size() < 2)
					continue;
				const size_t TopicLen = ((size_t)(unsigned char)Body[0] << 8) | (size_t)(unsigned char)Body[1];
				if(Body.size() < 2 + TopicLen)
					continue;
				const std::string Topic = Body.substr(2, TopicLen);
				size_t PayloadOffset = 2 + TopicLen;
				if(((Header >> 1) & 0x03) > 0)
					PayloadOffset += 2;
				if(PayloadOffset > Body.size())
					continue;
				const char *pPayload = Body.data() + PayloadOffset;
				const size_t PayloadSize = Body.size() - PayloadOffset;
				if(Topic.compare(0, PresencePrefix.size(), PresencePrefix) == 0)
				{
					const std::string Sender = Topic.substr(PresencePrefix.size());
					if(!Sender.empty() && Sender != m_aClientId)
						HandlePresence(Sender, pPayload, PayloadSize, Now);
				}
				else if(Topic.compare(0, AudioPrefix.size(), AudioPrefix) == 0)
				{
					const std::string Sender = Topic.substr(AudioPrefix.size());
					if(!Sender.empty() && Sender != m_aClientId)
						HandleAudio(Sender, pPayload, PayloadSize, Now);
				}
			}
			// SUBACK, PINGRESP and other broker replies need no handling.
		}
		if(!LinkAlive)
			break;

		const int64_t Now = time_get();
		if(!ConnAcked)
		{
			if(Now > HandshakeDeadline)
				break;
			continue;
		}

		if(Now - LastPing >= Freq * PING_INTERVAL_SECONDS)
		{
			QueuePacket(MakePingReqPacket());
			LastPing = Now;
		}
		if(Now - LastNameCheck >= Freq / 2)
		{
			LastNameCheck = Now;
			const SWanted Wanted = GetWanted();
			if(!Wanted.m_Name.empty() && Wanted.m_Name != PresencePayload)
			{
				PresencePayload = Wanted.m_Name;
				QueuePacket(MakePublishPacket(PresenceTopic, PresencePayload.data(), PresencePayload.size()));
				LastPresence = Now;
			}
		}
		if(Now - LastPresence >= Freq * PRESENCE_INTERVAL_SECONDS)
		{
			QueuePacket(MakePublishPacket(PresenceTopic, PresencePayload.data(), PresencePayload.size()));
			LastPresence = Now;
		}
		if(Now - LastExpire >= Freq / 2)
		{
			LastExpire = Now;
			ExpirePeers(Now);
		}
		if(Now - LastRoster >= Freq / 10)
		{
			LastRoster = Now;
			RebuildRoster(Now);
		}

		const uint32_t Generation = m_CaptureGeneration.load(std::memory_order_relaxed);
		const int Rate = m_CaptureRate.load(std::memory_order_relaxed);
		if(Generation != CaptureGenerationSeen || Rate != CaptureRateSeen)
		{
			CaptureGenerationSeen = Generation;
			CaptureRateSeen = Rate;
			if(pCaptureStream != nullptr)
			{
				SDL_FreeAudioStream(pCaptureStream);
				pCaptureStream = nullptr;
			}
			PendingPcm.clear();
			if(Rate > 0 && Rate != VOICE_SAMPLE_RATE)
				pCaptureStream = SDL_NewAudioStream(AUDIO_S16SYS, 1, Rate, AUDIO_S16SYS, 1, VOICE_SAMPLE_RATE);
		}

		if(m_TestTone.load(std::memory_order_relaxed))
		{
			if(NextTone == 0 || NextTone < Now - Freq / 5)
				NextTone = Now;
			while(NextTone <= Now)
			{
				int16_t aTone[VOICE_FRAME_SAMPLES];
				const double Step = 2.0 * 3.14159265358979323846 * 440.0 / (double)VOICE_SAMPLE_RATE;
				for(int i = 0; i < VOICE_FRAME_SAMPLES; i++)
				{
					aTone[i] = (int16_t)lround(sin(TonePhase) * 6000.0);
					TonePhase += Step;
					if(TonePhase > 2.0 * 3.14159265358979323846)
						TonePhase -= 2.0 * 3.14159265358979323846;
				}
				EmitFrame(aTone);
				NextTone += Freq / 50; // 20 ms
			}
		}
		else
		{
			RawSamples.clear();
			{
				std::lock_guard<std::mutex> Lock(m_CaptureMutex);
				if(!m_CaptureBuf.empty())
					RawSamples.swap(m_CaptureBuf);
			}
			if(!RawSamples.empty())
			{
				if(pCaptureStream != nullptr)
				{
					if(SDL_AudioStreamPut(pCaptureStream, RawSamples.data(), (int)(RawSamples.size() * sizeof(int16_t))) == 0)
					{
						int Available = SDL_AudioStreamAvailable(pCaptureStream);
						while(Available >= VOICE_FRAME_BYTES)
						{
							StreamChunk.resize(VOICE_FRAME_SAMPLES);
							const int Got = SDL_AudioStreamGet(pCaptureStream, StreamChunk.data(), VOICE_FRAME_BYTES);
							if(Got <= 0)
								break;
							Push48k(StreamChunk.data(), (size_t)Got / sizeof(int16_t));
							Available = SDL_AudioStreamAvailable(pCaptureStream);
						}
					}
				}
				else
				{
					Push48k(RawSamples.data(), RawSamples.size());
				}
			}
		}

		const bool SendingNow = TxActive && (Now - LastTx) < Freq / 4;
		if(SendingNow != m_Transmitting.load(std::memory_order_relaxed))
		{
			m_Transmitting.store(SendingNow, std::memory_order_relaxed);
			log_info("saguas/voice", SendingNow ? "voice transmit started" : "voice transmit stopped");
		}
	}

	if(pCaptureStream != nullptr)
		SDL_FreeAudioStream(pCaptureStream);
	opus_encoder_destroy(pEncoder);
	CloseVoiceSocket(Socket);
	ResetPeers();
	m_Transmitting.store(false, std::memory_order_relaxed);
	if(ConnAcked)
		log_info("saguas/voice", "voice connection closed");
	if(m_Enabled.load(std::memory_order_relaxed) && !m_Stop.load(std::memory_order_relaxed))
		m_Status.store((int)EStatus::CONNECTING, std::memory_order_relaxed);
	return ConnAcked;
}
