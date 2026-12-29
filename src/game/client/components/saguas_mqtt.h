#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_MQTT_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_MQTT_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

/* Minimal MQTT 3.1.1 connection (QoS 0). Every method must be called from the
 * same thread. */
class CSaguasMqtt
{
public:
	using FOnMessage = std::function<void(const std::string &Topic, const char *pData, size_t Size)>;

	CSaguasMqtt() = default;
	~CSaguasMqtt() { Close(); }
	CSaguasMqtt(const CSaguasMqtt &) = delete;
	CSaguasMqtt &operator=(const CSaguasMqtt &) = delete;

	// Blocks for a few seconds at most. Returns true if the broker accepted us.
	bool Connect(const char *pHost, const char *pPort, const char *pClientId);
	void Close();

	void Subscribe(const std::string &Topic);
	void Unsubscribe(const std::string &Topic);
	void Publish(const std::string &Topic, const std::string &Payload);
	// Bytes not sent yet: skip audio while the connection cannot keep up.
	size_t PendingBytes() const { return m_Out.size(); }

	// Sends, receives for up to TimeoutMs and keeps the link alive. Returns
	// false when the connection is lost.
	bool Poll(int TimeoutMs, const FOnMessage &OnMessage);

private:
	bool Flush();
	bool ReadPackets(const FOnMessage &OnMessage);

	intptr_t m_Socket = -1;
	std::string m_Out;
	std::string m_In;
	unsigned m_NextPacketId = 1;
	int64_t m_LastPing = 0;
	bool m_Accepted = false;
};

#endif
