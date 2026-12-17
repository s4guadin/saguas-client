#include "saguas_presence.h"

#include <base/secure.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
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

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
using PresenceSocket = SOCKET;
static constexpr PresenceSocket INVALID_PRESENCE_SOCKET = INVALID_SOCKET;
#else
using PresenceSocket = int;
static constexpr PresenceSocket INVALID_PRESENCE_SOCKET = -1;
#endif

namespace
{
	constexpr const char *PRESENCE_TOPIC_PREFIX = "saguas/v1/presence/";
	constexpr const char *PRESENCE_TOPIC_WILDCARD = "saguas/v1/presence/+";
	constexpr int64_t PRESENCE_TTL_SECONDS = 30;
	constexpr int64_t PRESENCE_PUBLISH_INTERVAL_SECONDS = 8;
	constexpr int MQTT_KEEPALIVE_SECONDS = 45;
	constexpr int64_t MQTT_PING_INTERVAL_SECONDS = 20;
	constexpr int MQTT_MAX_PACKET_SIZE = 64 * 1024;

	struct SBroker
	{
		const char *m_pHost;
		const char *m_pPort;
	};

	constexpr SBroker BROKERS[] = {
		{"broker.emqx.io", "1883"},
		{"test.mosquitto.org", "1883"},
		{"broker.hivemq.com", "1883"},
	};
	constexpr int NUM_BROKERS = (int)std::size(BROKERS);

	enum class EExtractResult
	{
		INCOMPLETE,
		OK,
		ERROR,
	};

	void SetSocketNonBlocking(PresenceSocket Socket, bool NonBlocking)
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

	void ClosePresenceSocket(PresenceSocket Socket)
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

	PresenceSocket OpenTcpSocket(const char *pHost, const char *pPort)
	{
		addrinfo Hints{};
		Hints.ai_family = AF_UNSPEC;
		Hints.ai_socktype = SOCK_STREAM;
		Hints.ai_protocol = IPPROTO_TCP;

		addrinfo *pResult = nullptr;
		if(getaddrinfo(pHost, pPort, &Hints, &pResult) != 0)
			return INVALID_PRESENCE_SOCKET;

		PresenceSocket Socket = INVALID_PRESENCE_SOCKET;
		for(addrinfo *pEntry = pResult; pEntry != nullptr; pEntry = pEntry->ai_next)
		{
			Socket = socket(pEntry->ai_family, pEntry->ai_socktype, pEntry->ai_protocol);
			if(Socket == INVALID_PRESENCE_SOCKET)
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
			{
				SetSocketNonBlocking(Socket, false);
				break;
			}

			ClosePresenceSocket(Socket);
			Socket = INVALID_PRESENCE_SOCKET;
		}

		freeaddrinfo(pResult);
		return Socket;
	}

	bool SendAll(PresenceSocket Socket, const char *pData, size_t Length)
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

	int RecvWithTimeout(PresenceSocket Socket, char *pBuffer, int BufferSize, int TimeoutMs)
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

	std::string MakeConnectPacket(const std::string &ClientId)
	{
		std::string Body;
		AppendString(Body, "MQTT");
		Body.push_back(4); // protocol level 3.1.1
		Body.push_back(2); // clean session
		AppendU16(Body, MQTT_KEEPALIVE_SECONDS);
		AppendString(Body, ClientId);

		std::string Packet;
		Packet.push_back((char)0x10);
		AppendVarint(Packet, Body.size());
		Packet += Body;
		return Packet;
	}

	std::string MakeSubscribePacket(unsigned short PacketId, const std::string &Topic)
	{
		std::string Body;
		AppendU16(Body, PacketId);
		AppendString(Body, Topic);
		Body.push_back(0); // QoS 0

		std::string Packet;
		Packet.push_back((char)0x82);
		AppendVarint(Packet, Body.size());
		Packet += Body;
		return Packet;
	}

	std::string MakePublishPacket(const std::string &Topic, const std::string &Payload, bool Retain)
	{
		std::string Body;
		AppendString(Body, Topic);
		Body += Payload;

		std::string Packet;
		Packet.push_back((char)(0x30 | (Retain ? 1 : 0)));
		AppendVarint(Packet, Body.size());
		Packet += Body;
		return Packet;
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
		if(Remaining > (size_t)MQTT_MAX_PACKET_SIZE)
			return EExtractResult::ERROR;
		if(Buffer.size() < Index + Remaining)
			return EExtractResult::INCOMPLETE;

		Header = (unsigned char)Buffer[0];
		Body.assign(Buffer, Index, Remaining);
		Buffer.erase(0, Index + Remaining);
		return EExtractResult::OK;
	}

	bool ValidServerAddress(const char *pAddress)
	{
		const size_t Length = pAddress != nullptr ? strlen(pAddress) : 0;
		if(Length == 0 || Length > 64)
			return false;
		for(size_t i = 0; i < Length; i++)
		{
			const unsigned char C = (unsigned char)pAddress[i];
			const bool Valid = (C >= '0' && C <= '9') || (C >= 'a' && C <= 'f') || (C >= 'A' && C <= 'F') ||
					   C == '.' || C == ':' || C == '[' || C == ']';
			if(!Valid)
				return false;
		}
		return true;
	}

	void SanitizeName(const char *pName, char *pOut, int OutSize)
	{
		pOut[0] = '\0';
		if(pName == nullptr || !str_utf8_check(pName))
			return;
		str_utf8_truncate(pOut, OutSize, pName, 48);
		for(char *p = pOut; *p != '\0'; p++)
		{
			const unsigned char C = (unsigned char)*p;
			if(C < 0x20 || C == 0x7F)
				*p = ' ';
		}
	}

	void BuildPresencePayload(const std::string &Server, const std::string &Name, char *pOut, int OutSize)
	{
		char aEscapedName[512];
		if(Name.empty() || !str_utf8_check(Name.c_str()))
			aEscapedName[0] = '\0';
		else
			EscapeJson(aEscapedName, sizeof(aEscapedName), Name.c_str());
		str_format(pOut, OutSize, "{\"s\":\"%s\",\"t\":%lld,\"n\":\"%s\"}", Server.c_str(), (long long)::time(nullptr), aEscapedName);
	}
} // namespace

CSaguasPresence::~CSaguasPresence()
{
	StopWorker();
}

void CSaguasPresence::OnShutdown()
{
	StopWorker();
}

void CSaguasPresence::StartWorker()
{
	if(m_Thread.joinable())
		return;
	m_Thread = std::thread(&CSaguasPresence::WorkerMain, this);
}

void CSaguasPresence::StopWorker()
{
	m_Stop.store(true);
	m_Enabled.store(false);
	if(m_Thread.joinable())
		m_Thread.join();
	m_Connected.store(false);
}

void CSaguasPresence::WorkerMain()
{
	while(!m_Stop.load())
	{
		if(!m_Enabled.load())
		{
			m_Connected.store(false);
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			continue;
		}

		const int Index = m_BrokerIndex.load() % NUM_BROKERS;
		const bool Handshake = RunConnection(BROKERS[Index].m_pHost, BROKERS[Index].m_pPort);
		m_Connected.store(false);
		m_BrokerIndex.fetch_add(1);

		if(!Handshake && !m_Stop.load())
		{
			for(int i = 0; i < 25 && !m_Stop.load(); i++)
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
	}
	m_Connected.store(false);
}

bool CSaguasPresence::RunConnection(const char *pHost, const char *pPort)
{
	const PresenceSocket Socket = OpenTcpSocket(pHost, pPort);
	if(Socket == INVALID_PRESENCE_SOCKET)
		return false;

	const std::string ConnectPacket = MakeConnectPacket(m_aClientId);
	bool ConnAck = false;
	bool HandshakeFailed = false;
	if(SendAll(Socket, ConnectPacket.data(), ConnectPacket.size()))
	{
		std::string Buffer;
		char aRead[4096];
		bool Subscribed = false;
		bool Running = true;
		std::string LastPublishedServer;
		int64_t LastPublish = 0;
		int64_t LastPing = 0;
		const int64_t Freq = time_freq();
		const int64_t HandshakeDeadline = time_get() + Freq * 5;

		while(Running && !m_Stop.load() && m_Enabled.load())
		{
			const int Received = RecvWithTimeout(Socket, aRead, sizeof(aRead), 100);
			if(Received == 0 || Received == -2)
				break;
			if(Received > 0)
			{
				Buffer.append(aRead, (size_t)Received);
				while(true)
				{
					unsigned char Header = 0;
					std::string Body;
					const EExtractResult Result = ExtractPacket(Buffer, Header, Body);
					if(Result == EExtractResult::INCOMPLETE)
						break;
					if(Result == EExtractResult::ERROR)
					{
						Running = false;
						break;
					}

					const unsigned char Type = Header & 0xF0;
					if(Type == 0x20) // CONNACK
					{
						if(Body.size() >= 2 && Body[1] == 0)
							ConnAck = true;
						else
							HandshakeFailed = true;
					}
					else if(Type == 0x30) // PUBLISH
					{
						HandlePublish(Header, Body);
					}
					else if(Type == 0xE0) // DISCONNECT from broker
					{
						Running = false;
						break;
					}
				}
				if(Buffer.size() > 128 * 1024)
					Buffer.clear();
			}

			if(HandshakeFailed)
				break;

			const int64_t NowNs = time_get();
			if(!ConnAck)
			{
				if(NowNs >= HandshakeDeadline)
					break;
				continue;
			}

			if(!Subscribed)
			{
				const std::string Subscribe = MakeSubscribePacket(1, PRESENCE_TOPIC_WILDCARD);
				if(!SendAll(Socket, Subscribe.data(), Subscribe.size()))
					break;
				Subscribed = true;
				LastPing = NowNs;
				m_Connected.store(true);
			}

			std::string OwnServer, OwnName;
			{
				std::lock_guard<std::mutex> Lock(m_StateMutex);
				OwnServer = m_OwnServer;
				OwnName = m_OwnName;
			}

			if(OwnServer != LastPublishedServer)
			{
				if(OwnServer.empty())
				{
					const std::string Clear = MakePublishPacket(m_OwnTopic, "", true);
					SendAll(Socket, Clear.data(), Clear.size());
				}
				else
				{
					char aPayload[640];
					BuildPresencePayload(OwnServer, OwnName, aPayload, sizeof(aPayload));
					const std::string Publish = MakePublishPacket(m_OwnTopic, aPayload, true);
					SendAll(Socket, Publish.data(), Publish.size());
				}
				LastPublishedServer = OwnServer;
				LastPublish = NowNs;
			}
			else if(!OwnServer.empty() && NowNs - LastPublish >= Freq * PRESENCE_PUBLISH_INTERVAL_SECONDS)
			{
				char aPayload[640];
				BuildPresencePayload(OwnServer, OwnName, aPayload, sizeof(aPayload));
				const std::string Publish = MakePublishPacket(m_OwnTopic, aPayload, true);
				SendAll(Socket, Publish.data(), Publish.size());
				LastPublish = NowNs;
			}

			if(NowNs - LastPing >= Freq * MQTT_PING_INTERVAL_SECONDS)
			{
				static const char PINGREQ[2] = {(char)0xC0, 0x00};
				SendAll(Socket, PINGREQ, sizeof(PINGREQ));
				LastPing = NowNs;
			}
		}

		if(!LastPublishedServer.empty())
		{
			const std::string Clear = MakePublishPacket(m_OwnTopic, "", true);
			SendAll(Socket, Clear.data(), Clear.size());
		}
	}

	if(ConnAck && !HandshakeFailed)
	{
		static const char DISCONNECT[2] = {(char)0xE0, 0x00};
		SendAll(Socket, DISCONNECT, sizeof(DISCONNECT));
	}

	ClosePresenceSocket(Socket);

	return ConnAck && !HandshakeFailed;
}

void CSaguasPresence::HandlePublish(unsigned char Header, const std::string &Body)
{
	const int Qos = (Header >> 1) & 3;
	const bool Retained = (Header & 1) != 0;
	if(Body.size() < 2)
		return;

	const size_t TopicLen = ((size_t)(unsigned char)Body[0] << 8) | (size_t)(unsigned char)Body[1];
	if(Body.size() < 2 + TopicLen)
		return;
	const std::string Topic = Body.substr(2, TopicLen);
	size_t Pos = 2 + TopicLen;
	if(Qos > 0)
		Pos += 2;
	if(Pos > Body.size())
		return;
	const std::string Payload = Body.substr(Pos);

	const size_t PrefixLen = strlen(PRESENCE_TOPIC_PREFIX);
	if(Topic.size() <= PrefixLen || Topic.compare(0, PrefixLen, PRESENCE_TOPIC_PREFIX) != 0)
		return;
	const std::string ClientId = Topic.substr(PrefixLen);
	if(ClientId.empty() || ClientId.size() > 32 || ClientId.find('/') != std::string::npos)
		return;

	if(Payload.empty())
	{
		std::lock_guard<std::mutex> Lock(m_EntriesMutex);
		m_Entries.erase(ClientId);
		return;
	}
	if(Payload.size() > 1024)
		return;

	json_value *pRoot = JsonParse(Payload.c_str(), Payload.size());
	if(pRoot == nullptr)
		return;
	if(pRoot->type != json_object)
	{
		json_value_free(pRoot);
		return;
	}

	const json_value *pServer = json_object_get(pRoot, "s");
	const json_value *pName = json_object_get(pRoot, "n");
	const json_value *pTime = json_object_get(pRoot, "t");

	std::string Server;
	if(pServer != nullptr && pServer->type == json_string)
	{
		const char *pStr = json_string_get(pServer);
		if(ValidServerAddress(pStr))
			Server = pStr;
	}
	std::string Name;
	if(pName != nullptr && pName->type == json_string)
	{
		char aName[96];
		SanitizeName(json_string_get(pName), aName, sizeof(aName));
		Name = aName;
	}
	int64_t SentAt = 0;
	bool HasSentAt = false;
	if(pTime != nullptr && pTime->type == json_integer)
	{
		SentAt = (int64_t)pTime->u.integer;
		HasSentAt = true;
	}
	json_value_free(pRoot);

	if(Server.empty())
		return;

	const int64_t Now = (int64_t)::time(nullptr);
	int64_t ExpireAt;
	if(Retained)
	{
		if(!HasSentAt)
			return;
		int64_t Age = Now - SentAt;
		if(Age >= PRESENCE_TTL_SECONDS)
			return;
		if(Age < 0)
			Age = 0;
		ExpireAt = Now + (PRESENCE_TTL_SECONDS - Age);
	}
	else
	{
		ExpireAt = Now + PRESENCE_TTL_SECONDS;
	}

	std::lock_guard<std::mutex> Lock(m_EntriesMutex);
	if(Retained)
	{
		const auto It = m_Entries.find(ClientId);
		if(It != m_Entries.end() && It->second.m_ExpireAt > ExpireAt)
			return;
	}
	SEntry Entry;
	Entry.m_Server = Server;
	Entry.m_Name = Name;
	Entry.m_ExpireAt = ExpireAt;
	m_Entries[ClientId] = std::move(Entry);
}

void CSaguasPresence::OnUpdate()
{
	if(!m_Initialized)
	{
		m_Initialized = true;

		unsigned char aRandom[6];
		secure_random_fill(aRandom, sizeof(aRandom));
		static const char HEX[] = "0123456789abcdef";
		char aHex[13];
		for(int i = 0; i < 6; i++)
		{
			aHex[i * 2] = HEX[(aRandom[i] >> 4) & 0xF];
			aHex[i * 2 + 1] = HEX[aRandom[i] & 0xF];
		}
		aHex[12] = '\0';
		str_format(m_aClientId, sizeof(m_aClientId), "sg%s", aHex);
		m_OwnTopic = PRESENCE_TOPIC_PREFIX;
		m_OwnTopic += m_aClientId;
		StartWorker();
	}

	const bool Enabled = g_Config.m_SgPresence != 0;
	m_Enabled.store(Enabled);

	std::string OwnServer, OwnName;
	if(Enabled && Client()->State() == IClient::STATE_ONLINE)
	{
		const NETADDR &Addr = Client()->ServerAddress();
		if(Addr.type != NETTYPE_INVALID)
		{
			char aAddr[NETADDR_MAXSTRSIZE];
			net_addr_str(&Addr, aAddr, sizeof(aAddr), true);
			OwnServer = aAddr;
		}
		const char *pName = Client()->PlayerName();
		if(pName != nullptr && str_utf8_check(pName))
		{
			char aName[96];
			SanitizeName(pName, aName, sizeof(aName));
			OwnName = aName;
		}
	}
	{
		std::lock_guard<std::mutex> Lock(m_StateMutex);
		if(m_OwnServer != OwnServer || m_OwnName != OwnName)
		{
			m_OwnServer = OwnServer;
			m_OwnName = OwnName;
		}
	}

	const int64_t Now = time_get();
	if(m_LastSnapshot == 0 || Now - m_LastSnapshot >= time_freq() / 2)
	{
		m_LastSnapshot = Now;
		RebuildSnapshot();
	}
}

void CSaguasPresence::RebuildSnapshot()
{
	const int64_t NowUnix = (int64_t)::time(nullptr);
	std::unordered_map<std::string, std::vector<std::string>> NamesByServer;
	{
		std::lock_guard<std::mutex> Lock(m_EntriesMutex);
		for(auto It = m_Entries.begin(); It != m_Entries.end();)
		{
			if(It->second.m_ExpireAt <= NowUnix)
			{
				It = m_Entries.erase(It);
				continue;
			}
			if(It->first != m_aClientId)
				NamesByServer[It->second.m_Server].push_back(It->second.m_Name);
			++It;
		}
	}

	{
		std::lock_guard<std::mutex> Lock(m_StateMutex);
		if(!m_OwnServer.empty())
			NamesByServer[m_OwnServer].push_back(m_OwnName.empty() ? std::string("?") : m_OwnName);
	}

	std::unordered_map<std::string, SServer> &Servers = m_Servers;
	// Drop servers that are gone, update the others in place so tooltip text
	// pointers stay stable while hovering.
	for(auto It = Servers.begin(); It != Servers.end();)
	{
		if(NamesByServer.find(It->first) == NamesByServer.end())
			It = Servers.erase(It);
		else
			++It;
	}
	for(auto &Entry : NamesByServer)
	{
		std::vector<std::string> &Names = Entry.second;
		std::sort(Names.begin(), Names.end(), [](const std::string &a, const std::string &b) {
			const int Cmp = str_comp_nocase(a.c_str(), b.c_str());
			return Cmp != 0 ? Cmp < 0 : a < b;
		});

		auto It = Servers.find(Entry.first);
		if(It == Servers.end())
			It = Servers.emplace(Entry.first, SServer{}).first;
		SServer &Server = It->second;
		Server.m_Count = (int)Names.size();

		std::string Joined;
		int Shown = 0;
		for(const std::string &Name : Names)
		{
			const size_t Needed = Name.size() + (Shown > 0 ? 2 : 0);
			if(Shown > 0 && Joined.size() + Needed > 300)
				break;
			if(Shown > 0)
				Joined += ", ";
			Joined += Name;
			Shown++;
		}
		if(Shown < (int)Names.size())
		{
			char aMore[32];
			str_format(aMore, sizeof(aMore), " +%d", (int)Names.size() - Shown);
			Joined += aMore;
		}
		str_format(Server.m_aTooltip, sizeof(Server.m_aTooltip), Localize("Saguas users (%d): %s"), Server.m_Count, Joined.c_str());
	}
}

const CSaguasPresence::SServer *CSaguasPresence::FindServer(const NETADDR *pAddrs, int NumAddrs) const
{
	if(pAddrs == nullptr)
		return nullptr;
	char aAddr[NETADDR_MAXSTRSIZE];
	for(int i = 0; i < NumAddrs; i++)
	{
		if(pAddrs[i].type == NETTYPE_INVALID)
			continue;
		net_addr_str(&pAddrs[i], aAddr, sizeof(aAddr), true);
		const auto It = m_Servers.find(aAddr);
		if(It != m_Servers.end())
			return &It->second;
	}
	return nullptr;
}
