#include "saguas_mqtt.h"

#include <base/time.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>

namespace
{
	constexpr int KEEPALIVE_SECONDS = 45;
	constexpr int PING_INTERVAL_SECONDS = 20;
	constexpr int CONNECT_TIMEOUT_SECONDS = 5;
	constexpr size_t MAX_PACKET_SIZE = 64 * 1024;

#if defined(_WIN32)
	using NativeSocket = SOCKET;
	constexpr int SEND_FLAGS = 0;
	void CloseNative(intptr_t Socket) { closesocket((SOCKET)Socket); }
	void SetNonBlocking(intptr_t Socket)
	{
		u_long Mode = 1;
		ioctlsocket((SOCKET)Socket, FIONBIO, &Mode);
	}
	bool WouldBlock()
	{
		const int Error = WSAGetLastError();
		return Error == WSAEWOULDBLOCK || Error == WSAEINPROGRESS;
	}
#else
	using NativeSocket = int;
	constexpr int SEND_FLAGS = MSG_NOSIGNAL;
	void CloseNative(intptr_t Socket) { close((int)Socket); }
	void SetNonBlocking(intptr_t Socket)
	{
		fcntl((int)Socket, F_SETFL, fcntl((int)Socket, F_GETFL, 0) | O_NONBLOCK);
	}
	bool WouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS; }
#endif

	int WaitSocket(intptr_t Socket, bool Write, int TimeoutMs)
	{
		fd_set Set;
		FD_ZERO(&Set);
		FD_SET((NativeSocket)Socket, &Set);
		timeval Timeout{TimeoutMs / 1000, (TimeoutMs % 1000) * 1000};
		return select((int)Socket + 1, Write ? nullptr : &Set, Write ? &Set : nullptr, nullptr, &Timeout);
	}

	intptr_t OpenSocket(const char *pHost, const char *pPort)
	{
		addrinfo Hints{};
		Hints.ai_family = AF_UNSPEC;
		Hints.ai_socktype = SOCK_STREAM;
		Hints.ai_protocol = IPPROTO_TCP;
		addrinfo *pResult = nullptr;
		if(getaddrinfo(pHost, pPort, &Hints, &pResult) != 0)
			return -1;

		intptr_t Socket = -1;
		for(const addrinfo *pEntry = pResult; pEntry != nullptr; pEntry = pEntry->ai_next)
		{
			Socket = (intptr_t)socket(pEntry->ai_family, pEntry->ai_socktype, pEntry->ai_protocol);
			if(Socket == -1)
				continue;
			SetNonBlocking(Socket);
			if(connect((NativeSocket)Socket, pEntry->ai_addr, (int)pEntry->ai_addrlen) == 0)
				break;
			if(WouldBlock() && WaitSocket(Socket, true, 1500) > 0)
			{
				int Error = 0;
				socklen_t Length = sizeof(Error);
				if(getsockopt((NativeSocket)Socket, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length) == 0 && Error == 0)
					break;
			}
			CloseNative(Socket);
			Socket = -1;
		}
		freeaddrinfo(pResult);
		return Socket;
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

	void AppendPacket(std::string &Out, unsigned char Header, const std::string &Body)
	{
		Out.push_back((char)Header);
		size_t Size = Body.size();
		do
		{
			unsigned char Byte = (unsigned char)(Size % 128);
			Size /= 128;
			if(Size > 0)
				Byte |= 0x80;
			Out.push_back((char)Byte);
		} while(Size > 0);
		Out += Body;
	}
} // namespace

bool CSaguasMqtt::Connect(const char *pHost, const char *pPort, const char *pClientId)
{
	Close();
	m_Socket = OpenSocket(pHost, pPort);
	if(m_Socket == -1)
		return false;

	std::string Body;
	AppendString(Body, "MQTT");
	Body.push_back(4); // protocol level 3.1.1
	Body.push_back(2); // clean session
	AppendU16(Body, KEEPALIVE_SECONDS);
	AppendString(Body, pClientId);
	AppendPacket(m_Out, 0x10, Body);

	m_LastPing = time_get();
	const int64_t Deadline = time_get() + time_freq() * CONNECT_TIMEOUT_SECONDS;
	while(!m_Accepted && time_get() < Deadline)
	{
		if(!Poll(50, nullptr))
			return false;
	}
	if(!m_Accepted)
		Close();
	return m_Accepted;
}

void CSaguasMqtt::Close()
{
	if(m_Socket != -1)
	{
		if(m_Accepted)
		{
			AppendPacket(m_Out, 0xE0, "");
			Flush();
		}
		CloseNative(m_Socket);
	}
	m_Socket = -1;
	m_Out.clear();
	m_In.clear();
	m_Accepted = false;
}

void CSaguasMqtt::Subscribe(const std::string &Topic)
{
	std::string Body;
	AppendU16(Body, m_NextPacketId);
	m_NextPacketId = m_NextPacketId % 65535 + 1;
	AppendString(Body, Topic);
	Body.push_back(0); // QoS 0
	AppendPacket(m_Out, 0x82, Body);
}

void CSaguasMqtt::Unsubscribe(const std::string &Topic)
{
	std::string Body;
	AppendU16(Body, m_NextPacketId);
	m_NextPacketId = m_NextPacketId % 65535 + 1;
	AppendString(Body, Topic);
	AppendPacket(m_Out, 0xA2, Body);
}

void CSaguasMqtt::Publish(const std::string &Topic, const std::string &Payload)
{
	std::string Body;
	AppendString(Body, Topic);
	Body += Payload;
	AppendPacket(m_Out, 0x30, Body);
}

bool CSaguasMqtt::Flush()
{
	while(!m_Out.empty())
	{
		const int Sent = (int)send((NativeSocket)m_Socket, m_Out.data(), (int)std::min<size_t>(m_Out.size(), 32 * 1024), SEND_FLAGS);
		if(Sent <= 0)
			return Sent < 0 && WouldBlock();
		m_Out.erase(0, (size_t)Sent);
	}
	return true;
}

bool CSaguasMqtt::ReadPackets(const FOnMessage &OnMessage)
{
	while(m_In.size() >= 2)
	{
		size_t Size = 0;
		size_t Pos = 1;
		int Shift = 0;
		while(true)
		{
			if(Pos >= m_In.size())
				return true;
			const unsigned char Byte = (unsigned char)m_In[Pos++];
			Size |= (size_t)(Byte & 0x7F) << Shift;
			Shift += 7;
			if(!(Byte & 0x80))
				break;
			if(Shift > 21)
				return false;
		}
		if(Size > MAX_PACKET_SIZE)
			return false;
		if(m_In.size() < Pos + Size)
			return true;

		const unsigned char Header = (unsigned char)m_In[0];
		const std::string Body = m_In.substr(Pos, Size);
		m_In.erase(0, Pos + Size);
		switch(Header & 0xF0)
		{
		case 0x20: // CONNACK
			if(Body.size() < 2 || Body[1] != 0)
				return false;
			m_Accepted = true;
			break;
		case 0x30: // PUBLISH
		{
			if(Body.size() < 2)
				break;
			const size_t TopicSize = ((size_t)(unsigned char)Body[0] << 8) | (size_t)(unsigned char)Body[1];
			const size_t Payload = 2 + TopicSize + (((Header >> 1) & 3) != 0 ? 2 : 0);
			if(Body.size() >= Payload && OnMessage)
				OnMessage(Body.substr(2, TopicSize), Body.data() + Payload, Body.size() - Payload);
			break;
		}
		default: // SUBACK, UNSUBACK and PINGRESP need no handling.
			break;
		}
	}
	return true;
}

bool CSaguasMqtt::Poll(int TimeoutMs, const FOnMessage &OnMessage)
{
	if(m_Socket == -1)
		return false;
	const int64_t Now = time_get();
	if(m_Accepted && Now - m_LastPing > time_freq() * PING_INTERVAL_SECONDS)
	{
		AppendPacket(m_Out, 0xC0, "");
		m_LastPing = Now;
	}

	bool Alive = Flush();
	if(Alive && WaitSocket(m_Socket, false, TimeoutMs) > 0)
	{
		char aBuf[16 * 1024];
		const int Received = (int)recv((NativeSocket)m_Socket, aBuf, sizeof(aBuf), 0);
		if(Received > 0)
		{
			m_In.append(aBuf, (size_t)Received);
			Alive = ReadPackets(OnMessage);
		}
		else
		{
			Alive = Received < 0 && WouldBlock();
		}
	}
	if(!Alive)
	{
		m_Accepted = false;
		Close();
	}
	return Alive;
}
