#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_PRESENCE_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_PRESENCE_H

#include <base/net.h>
#include <base/types.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

#include <game/client/component.h>

/**
 * Saguas client presence.
 *
 * Clients announce the server they are connected to on a small MQTT presence
 * relay and show how many users of this client (and who) are on each server in
 * the server browser. The worker thread owns the connection; the main thread
 * only reads the periodic snapshot.
 */
class CSaguasPresence : public CComponent
{
public:
	struct SServer
	{
		int m_Count = 0;
		char m_aTooltip[512] = "";
	};

	CSaguasPresence() = default;
	~CSaguasPresence() override;
	int Sizeof() const override { return sizeof(*this); }

	void OnUpdate() override;
	void OnShutdown() override;

	const SServer *FindServer(const NETADDR *pAddrs, int NumAddrs) const;
	bool IsRelayConnected() const { return m_Connected.load(std::memory_order_relaxed); }

private:
	struct SEntry
	{
		std::string m_Server;
		std::string m_Name;
		int64_t m_ExpireAt = 0;
	};

	void StartWorker();
	void StopWorker();
	void WorkerMain();
	bool RunConnection(const char *pHost, const char *pPort);
	void HandlePublish(unsigned char Header, const std::string &Body);
	void RebuildSnapshot();

	std::thread m_Thread;
	std::atomic<bool> m_Stop{false};
	std::atomic<bool> m_Enabled{false};
	std::atomic<bool> m_Connected{false};
	std::atomic<int> m_BrokerIndex{0};

	std::mutex m_StateMutex;
	std::string m_OwnServer;
	std::string m_OwnName;

	std::mutex m_EntriesMutex;
	std::unordered_map<std::string, SEntry> m_Entries;

	char m_aClientId[24] = "";
	std::string m_OwnTopic;
	bool m_Initialized = false;
	int64_t m_LastSnapshot = 0;
	std::unordered_map<std::string, SServer> m_Servers;
};

#endif
