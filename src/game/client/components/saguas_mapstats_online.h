#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_MAPSTATS_ONLINE_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_MAPSTATS_ONLINE_H

#include "saguas_mapstats_db.h"

#include <memory>

class IHttp;
class IHttpRequest;

class CSaguasMapStatsOnline
{
public:
	enum class EStatus
	{
		IDLE,
		LOADING,
		DONE,
		ERROR,
	};

	CSaguasMapStatsOnline() = default;
	~CSaguasMapStatsOnline();

	CSaguasMapStatsOnline(const CSaguasMapStatsOnline &) = delete;
	CSaguasMapStatsOnline &operator=(const CSaguasMapStatsOnline &) = delete;

	bool Fetch(const char *pPlayer, IHttp *pHttp);
	void SetCached(const SMapStatsOnlineCache &Entry);
	void Reset();
	void Abort();
	void OnUpdate();
	bool ConsumeResult(SMapStatsOnlineCache *pOut);

	EStatus Status() const { return m_Status; }
	bool IsLoading() const { return m_Status == EStatus::LOADING; }
	const char *StatusText() const { return m_aStatusText; }
	const char *Query() const { return m_aQuery; }
	const SMapStatsOnlineCache &Profile() const { return m_Profile; }

private:
	void SetStatus(EStatus Status, const char *pText);

	std::shared_ptr<IHttpRequest> m_pRequest;
	char m_aQuery[64] = "";
	SMapStatsOnlineCache m_Profile;
	EStatus m_Status = EStatus::IDLE;
	char m_aStatusText[192] = "";
	bool m_NewResult = false;
};

#endif
