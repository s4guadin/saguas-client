/* Saguas Twitch chat: read-only IRC connection and tab helpers. */

#include "saguas_twitch.h"

#include <base/secure.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/http.h>
#include <engine/shared/config.h>
#include <engine/shared/json.h>

#include <game/client/gameclient.h>
#include <game/localization.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

#include <chrono>
#include <cctype>
#include <cstring>
#include <utility>

#if defined(_WIN32)
using TwitchSocket = SOCKET;
static constexpr TwitchSocket INVALID_TWITCH_SOCKET = INVALID_SOCKET;
#else
using TwitchSocket = int;
static constexpr TwitchSocket INVALID_TWITCH_SOCKET = -1;
#endif

namespace
{
	void SetSocketNonBlocking(TwitchSocket Socket, bool NonBlocking)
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

	void CloseTwitchSocket(TwitchSocket Socket)
	{
#if defined(_WIN32)
		closesocket(Socket);
#else
		close(Socket);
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

	TwitchSocket OpenTwitchSocket()
	{
		addrinfo Hints{};
		Hints.ai_family = AF_UNSPEC;
		Hints.ai_socktype = SOCK_STREAM;
		Hints.ai_protocol = IPPROTO_TCP;

		addrinfo *pResult = nullptr;
		if(getaddrinfo("irc.chat.twitch.tv", "6667", &Hints, &pResult) != 0)
			return INVALID_TWITCH_SOCKET;

		TwitchSocket Socket = INVALID_TWITCH_SOCKET;
		for(addrinfo *pEntry = pResult; pEntry != nullptr; pEntry = pEntry->ai_next)
		{
			Socket = socket(pEntry->ai_family, pEntry->ai_socktype, pEntry->ai_protocol);
			if(Socket == INVALID_TWITCH_SOCKET)
				continue;

			SetSocketNonBlocking(Socket, true);
			const int Result = connect(Socket, pEntry->ai_addr, (int)pEntry->ai_addrlen);
			bool Connected = Result == 0;
			if(!Connected && ConnectInProgress())
			{
				fd_set WriteSet;
				FD_ZERO(&WriteSet);
				FD_SET(Socket, &WriteSet);
				timeval Timeout{4, 0};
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
			{
				SetSocketNonBlocking(Socket, false);
				break;
			}

			CloseTwitchSocket(Socket);
			Socket = INVALID_TWITCH_SOCKET;
		}

		freeaddrinfo(pResult);
		return Socket;
	}

	bool SendAll(TwitchSocket Socket, const char *pData, size_t Length)
	{
		while(Length > 0)
		{
#if defined(_WIN32)
			const int Sent = send(Socket, pData, (int)Length, 0);
#else
			const int Sent = send(Socket, pData, (int)Length, MSG_NOSIGNAL);
#endif
			if(Sent <= 0)
				return false;
			pData += Sent;
			Length -= (size_t)Sent;
		}
		return true;
	}

	bool SendLine(TwitchSocket Socket, const char *pLine)
	{
		std::string Line(pLine);
		Line += "\r\n";
		return SendAll(Socket, Line.data(), Line.size());
	}

	int RecvWithTimeout(TwitchSocket Socket, char *pBuffer, int BufferSize, int TimeoutMs)
	{
		fd_set ReadSet;
		FD_ZERO(&ReadSet);
		FD_SET(Socket, &ReadSet);
		timeval Timeout{TimeoutMs / 1000, (TimeoutMs % 1000) * 1000};
#if defined(_WIN32)
		const int Selected = select(0, &ReadSet, nullptr, nullptr, &Timeout);
#else
		const int Selected = select(Socket + 1, &ReadSet, nullptr, nullptr, &Timeout);
#endif
		if(Selected == 0)
			return -1;
		if(Selected < 0)
			return -2;

		const int Received = recv(Socket, pBuffer, BufferSize, 0);
		if(Received == 0)
			return 0;
		if(Received < 0)
			return -2;
		return Received;
	}

	std::string NormalizeTwitchChannel(const char *pInput)
	{
		if(pInput == nullptr)
			return {};

		std::string Channel(pInput);
		while(!Channel.empty() && std::isspace((unsigned char)Channel.front()))
			Channel.erase(Channel.begin());
		while(!Channel.empty() && std::isspace((unsigned char)Channel.back()))
			Channel.pop_back();
		for(char &Character : Channel)
			Character = (char)std::tolower((unsigned char)Character);

		const size_t Prefix = Channel.find("twitch.tv/");
		if(Prefix != std::string::npos)
			Channel.erase(0, Prefix + 10);

		while(!Channel.empty() && (Channel.front() == '#' || Channel.front() == '@' || Channel.front() == '/'))
			Channel.erase(Channel.begin());

		std::string Result;
		for(const char Character : Channel)
		{
			if((Character >= 'a' && Character <= 'z') || (Character >= '0' && Character <= '9') || Character == '_')
				Result.push_back(Character);
			else
				break;
		}

		if(Result.size() < 2 || Result.size() > 25)
			return {};
		return Result;
	}

	std::string UnescapeTwitchTag(const std::string &Value)
	{
		std::string Result;
		Result.reserve(Value.size());
		for(size_t i = 0; i < Value.size(); ++i)
		{
			if(Value[i] == '\\' && i + 1 < Value.size())
			{
				const char Next = Value[++i];
				switch(Next)
				{
				case 's': Result.push_back(' '); break;
				case ':': Result.push_back(';'); break;
				case 'r': Result.push_back('\r'); break;
				case 'n': Result.push_back('\n'); break;
				default: Result.push_back(Next); break;
				}
			}
			else
			{
				Result.push_back(Value[i]);
			}
		}
		return Result;
	}

	std::string SanitizeTwitchText(const std::string &Text)
	{
		std::string Result;
		Result.reserve(Text.size());
		for(const char Character : Text)
		{
			const unsigned char Code = (unsigned char)Character;
			if(Code < 0x20 || Code == 0x7F)
				continue;
			Result.push_back(Character);
		}

		if(Result.size() > 400)
		{
			char aBuffer[512];
			str_utf8_truncate(aBuffer, sizeof(aBuffer), Result.c_str(), 400);
			Result = aBuffer;
		}
		return Result;
	}

	bool ParseTwitchPrivmsg(const std::string &Line, std::string &OutMessage)
	{
		std::string Rest = Line;
		std::string DisplayName;

		if(!Rest.empty() && Rest.front() == '@')
		{
			const size_t Space = Rest.find(' ');
			if(Space == std::string::npos)
				return false;
			const std::string Tags = Rest.substr(1, Space - 1);
			Rest.erase(0, Space + 1);

			size_t Start = 0;
			while(Start <= Tags.size())
			{
				const size_t End = Tags.find(';', Start);
				const std::string Tag = Tags.substr(Start, End == std::string::npos ? std::string::npos : End - Start);
				if(Tag.rfind("display-name=", 0) == 0)
					DisplayName = UnescapeTwitchTag(Tag.substr(13));
				if(End == std::string::npos)
					break;
				Start = End + 1;
			}
		}

		std::string PrefixNick;
		if(!Rest.empty() && Rest.front() == ':')
		{
			const size_t Space = Rest.find(' ');
			if(Space == std::string::npos)
				return false;
			const size_t Bang = Rest.find('!', 1);
			if(Bang != std::string::npos && Bang < Space)
				PrefixNick = Rest.substr(1, Bang - 1);
			else
				PrefixNick = Rest.substr(1, Space - 1);
			Rest.erase(0, Space + 1);
		}

		if(Rest.rfind("PRIVMSG ", 0) != 0)
			return false;

		const size_t ChannelEnd = Rest.find(' ', 8);
		if(ChannelEnd == std::string::npos)
			return false;

		const size_t TextStart = Rest.find(" :", ChannelEnd);
		if(TextStart == std::string::npos)
			return false;

		std::string Text = Rest.substr(TextStart + 2);
		if(Text.empty())
			return false;

		bool Action = false;
		if(Text.size() >= 9 && Text.rfind("\x01" "ACTION ", 0) == 0)
		{
			Action = true;
			Text = Text.substr(8);
			if(!Text.empty() && Text.back() == '\x01')
				Text.pop_back();
		}

		if(DisplayName.empty())
			DisplayName = PrefixNick;
		if(DisplayName.empty())
			DisplayName = "twitch";

		char aLine[600];
		if(Action)
			str_format(aLine, sizeof(aLine), "* %s %s", DisplayName.c_str(), Text.c_str());
		else
			str_format(aLine, sizeof(aLine), "%s: %s", DisplayName.c_str(), Text.c_str());

		OutMessage = SanitizeTwitchText(aLine);
		return !OutMessage.empty();
	}
} // namespace

CSaguasTwitch::~CSaguasTwitch()
{
	m_Stop = true;
	m_Enabled = false;
	ShutdownSocket();
	{
		std::lock_guard<std::mutex> Lock(m_ChannelMutex);
		m_ChannelString.clear();
	}
	if(m_Thread.joinable())
		m_Thread.join();

	if(m_pAvatarUserRequest)
		m_pAvatarUserRequest->Abort();
	if(m_pAvatarImageRequest)
		m_pAvatarImageRequest->Abort();
	m_pAvatarUserRequest.reset();
	m_pAvatarImageRequest.reset();
}

bool CSaguasTwitch::Connect(const char *pChannel)
{
	const std::string Channel = NormalizeTwitchChannel(pChannel);
	if(Channel.empty())
	{
		m_Enabled = false;
		m_Generation++;
		ShutdownSocket();
		SetStatus(EStatus::INVALID);
		UpdateStatusText();
		return false;
	}

	{
		std::lock_guard<std::mutex> Lock(m_ChannelMutex);
		m_ChannelString = Channel;
	}
	str_copy(m_aChannel, Channel.c_str(), sizeof(m_aChannel));

	{
		std::lock_guard<std::mutex> Lock(m_MessagesMutex);
		m_Messages.clear();
	}

	m_Enabled = true;
	m_Generation++;
	ShutdownSocket();
	SetStatus(EStatus::CONNECTING);
	UpdateStatusText();
	FetchAvatar();

	if(!m_Running.exchange(true))
		m_Thread = std::thread(&CSaguasTwitch::WorkerMain, this);

	return true;
}

void CSaguasTwitch::Disconnect()
{
	m_Enabled = false;
	m_Generation++;
	ShutdownSocket();
	SetStatus(EStatus::DISCONNECTED);
	UpdateStatusText();
}

void CSaguasTwitch::PlayTestSound()
{
	if(g_Config.m_SgTwitchSoundVolume <= 0)
		return;
	GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_CHAT_HIGHLIGHT, g_Config.m_SgTwitchSoundVolume / 100.0f);
}

bool CSaguasTwitch::MatchesChannel(const char *pChannel) const
{
	const std::string Channel = NormalizeTwitchChannel(pChannel);
	return !Channel.empty() && str_comp_nocase(Channel.c_str(), m_aChannel) == 0;
}

bool CSaguasTwitch::IsValidChannel(const char *pChannel) const
{
	return !NormalizeTwitchChannel(pChannel).empty();
}

void CSaguasTwitch::OnUpdate()
{
	if(!m_StartupAttempted)
	{
		m_StartupAttempted = true;
		if(g_Config.m_SgTwitchChannel[0] != '\0')
			Connect(g_Config.m_SgTwitchChannel);
	}

	UpdateStatusText();
	DrainMessages();
	UpdateAvatarFetch();
}

void CSaguasTwitch::WorkerMain()
{
	while(!m_Stop.load())
	{
		if(!m_Enabled.load())
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			continue;
		}

		std::string Channel;
		{
			std::lock_guard<std::mutex> Lock(m_ChannelMutex);
			Channel = m_ChannelString;
		}
		if(Channel.empty())
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
			continue;
		}

		const int Generation = m_Generation.load();
		if(!m_Enabled.load() || Generation != m_Generation.load())
			continue;

		SetStatus(EStatus::CONNECTING);
		if(!RunConnection(Channel, Generation))
		{
			if(m_Stop.load())
				break;
			if(!m_Enabled.load())
				SetStatus(EStatus::DISCONNECTED);
			else if(Generation == m_Generation.load())
			{
				SetStatus(EStatus::ERROR);
				std::this_thread::sleep_for(std::chrono::seconds(3));
			}
		}
	}
	m_Running = false;
}

bool CSaguasTwitch::RunConnection(const std::string &Channel, int Generation)
{
	const TwitchSocket Socket = OpenTwitchSocket();
	if(Socket == INVALID_TWITCH_SOCKET)
		return false;

	{
		std::lock_guard<std::mutex> Lock(m_SocketMutex);
		m_Socket = (std::intptr_t)Socket;
	}

	bool Connected = false;
	bool Reconnect = false;
	if(m_Enabled.load() && Generation == m_Generation.load())
	{
		Connected = true;
		SetStatus(EStatus::CONNECTED);

		const std::string Nick = "justinfan" + std::to_string(10000 + secure_rand_below(90000));
		const std::string Join = "JOIN #" + Channel;
		if(!SendLine(Socket, ("NICK " + Nick).c_str()) ||
			!SendLine(Socket, "CAP REQ :twitch.tv/tags twitch.tv/commands") ||
			!SendLine(Socket, Join.c_str()))
		{
			Connected = false;
		}
	}

	std::string Buffer;
	char aReadBuffer[4096];
	while(Connected && !m_Stop.load() && m_Enabled.load() && Generation == m_Generation.load())
	{
		const int Received = RecvWithTimeout(Socket, aReadBuffer, sizeof(aReadBuffer), 250);
		if(Received == -1)
			continue;
		if(Received <= 0)
			break;

		Buffer.append(aReadBuffer, (size_t)Received);
		size_t Newline;
		while((Newline = Buffer.find('\n')) != std::string::npos)
		{
			std::string Line = Buffer.substr(0, Newline);
			Buffer.erase(0, Newline + 1);
			if(!Line.empty() && Line.back() == '\r')
				Line.pop_back();
			if(Line.empty())
				continue;

			if(Line.rfind("PING ", 0) == 0)
			{
				if(!SendLine(Socket, ("PONG " + Line.substr(5)).c_str()))
				{
					Connected = false;
					break;
				}
				continue;
			}

			if(Line == "RECONNECT" || Line.find(" RECONNECT") != std::string::npos)
			{
				Reconnect = true;
				break;
			}

			std::string Message;
			if(ParseTwitchPrivmsg(Line, Message))
				PushMessage(std::move(Message));
		}

		if(Buffer.size() > 128 * 1024)
			Buffer.clear();
	}

	{
		std::lock_guard<std::mutex> Lock(m_SocketMutex);
		if(m_Socket == (std::intptr_t)Socket)
			m_Socket = -1;
	}
	CloseTwitchSocket(Socket);

	if(Reconnect)
		return true;
	return Connected && (!m_Enabled.load() || Generation != m_Generation.load());
}

void CSaguasTwitch::UpdateStatusText()
{
	switch(Status())
	{
	case EStatus::CONNECTED:
		str_format(m_aStatusText, sizeof(m_aStatusText), Localize("Connected to #%s"), m_aChannel);
		break;
	case EStatus::CONNECTING:
		str_format(m_aStatusText, sizeof(m_aStatusText), Localize("Connecting to #%s..."), m_aChannel);
		break;
	case EStatus::ERROR:
		str_copy(m_aStatusText, Localize("Connection failed. Retrying..."));
		break;
	case EStatus::INVALID:
		str_copy(m_aStatusText, Localize("Enter a valid Twitch channel"));
		break;
	case EStatus::DISCONNECTED:
	default:
		str_copy(m_aStatusText, Localize("Disconnected"));
		break;
	}
}

void CSaguasTwitch::DrainMessages()
{
	std::deque<std::string> Messages;
	{
		std::lock_guard<std::mutex> Lock(m_MessagesMutex);
		if(m_Messages.empty())
			return;
		Messages.swap(m_Messages);
	}

	for(const std::string &Message : Messages)
	{
		char aLine[512];
		str_copy(aLine, Message.c_str(), sizeof(aLine));
		GameClient()->m_Chat.AddTwitchLine(aLine);
	}

	if(g_Config.m_SgTwitchSound && !Messages.empty())
	{
		const double Now = time();
		if(Now - m_LastSound >= 1.0)
		{
			m_LastSound = Now;
			PlayTestSound();
		}
	}
}

void CSaguasTwitch::ShutdownSocket()
{
	std::lock_guard<std::mutex> Lock(m_SocketMutex);
	if(m_Socket == -1)
		return;
#if defined(_WIN32)
	shutdown((SOCKET)m_Socket, SD_BOTH);
#else
	shutdown((int)m_Socket, SHUT_RDWR);
#endif
}

void CSaguasTwitch::PushMessage(std::string &&Line)
{
	std::lock_guard<std::mutex> Lock(m_MessagesMutex);
	if(m_Messages.size() >= 64)
		m_Messages.pop_front();
	m_Messages.push_back(std::move(Line));
}

void CSaguasTwitch::FetchAvatar()
{
	if(m_pAvatarUserRequest)
		m_pAvatarUserRequest->Abort();
	if(m_pAvatarImageRequest)
		m_pAvatarImageRequest->Abort();
	m_pAvatarUserRequest.reset();
	m_pAvatarImageRequest.reset();

	if(m_AvatarTexture.IsValid())
	{
		Graphics()->UnloadTexture(&m_AvatarTexture);
		m_AvatarTexture.Invalidate();
	}

	if(m_aChannel[0] == '\0')
		return;

	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "https://api.ivr.fi/v2/twitch/user?login=%s", m_aChannel);
	std::shared_ptr<IHttpRequest> pRequest = HttpGet(aUrl);
	pRequest->Timeout(CTimeout{10000, 0, 0, 0});
	pRequest->MaxResponseSize(1024 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::FAILURE);
	GameClient()->Http()->Run(pRequest);
	m_pAvatarUserRequest = pRequest;
}

void CSaguasTwitch::UpdateAvatarFetch()
{
	if(m_pAvatarUserRequest && m_pAvatarUserRequest->Done())
	{
		std::shared_ptr<IHttpRequest> pRequest = m_pAvatarUserRequest;
		m_pAvatarUserRequest.reset();

		json_value *pJson = pRequest->State() == EHttpState::DONE ? pRequest->ResultJson() : nullptr;
		if(pJson != nullptr)
		{
			const json_value *pUser = json_array_get(pJson, 0);
			const char *pLogo = pUser != nullptr ? json_string_get(json_object_get(pUser, "logo")) : nullptr;
			if(pLogo != nullptr && pLogo[0] != '\0')
			{
				const char *pImageUrl = str_startswith(pLogo, "https://") != nullptr ? pLogo + 8 : pLogo;
				char aUrl[1024];
				str_format(aUrl, sizeof(aUrl), "https://images.weserv.nl/?url=%s&output=png&w=64&h=64&fit=cover", pImageUrl);
				std::shared_ptr<IHttpRequest> pImageRequest = HttpGet(aUrl);
				pImageRequest->Timeout(CTimeout{10000, 0, 0, 0});
				pImageRequest->MaxResponseSize(2 * 1024 * 1024);
				pImageRequest->WriteToMemory();
				pImageRequest->LogProgress(HTTPLOG::FAILURE);
				GameClient()->Http()->Run(pImageRequest);
				m_pAvatarImageRequest = pImageRequest;
			}
			json_value_free(pJson);
		}
	}

	if(m_pAvatarImageRequest && m_pAvatarImageRequest->Done())
	{
		std::shared_ptr<IHttpRequest> pRequest = m_pAvatarImageRequest;
		m_pAvatarImageRequest.reset();

		if(pRequest->State() == EHttpState::DONE)
		{
			unsigned char *pData = nullptr;
			size_t DataSize = 0;
			pRequest->Result(&pData, &DataSize);
			if(pData != nullptr && DataSize > 0)
			{
				CImageInfo Image;
				if(Graphics()->LoadPng(Image, pData, DataSize, "saguas twitch avatar"))
				{
					IGraphics::CTextureHandle OldTexture = m_AvatarTexture;
					m_AvatarTexture = Graphics()->LoadTextureRawMove(Image, 0, "saguas twitch avatar");
					if(OldTexture.IsValid())
						Graphics()->UnloadTexture(&OldTexture);
				}
			}
		}
	}
}
