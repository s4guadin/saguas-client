#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_MAPSTATS_DB_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_MAPSTATS_DB_H

#include <base/types.h>

#include <engine/sqlite.h>

#include <vector>

class IStorage;

struct SMapStatsData
{
	int m_MapId = -1;
	int m_PlayerId = -1;
	bool m_HasBest = false;
	int m_BestTimeMs = 0;
	int m_BestRunId = -1;
	int m_Finishes = 0;
	int m_Attempts = 0;
	bool m_HasLast = false;
	int m_LastTimeMs = 0;
	int m_LastDiffMs = 0;
	int64_t m_LastFinishedAt = 0;
	int m_Freezes = 0;
	int m_Deaths = 0;
	int m_Saves = 0;
	int m_TimesSaved = 0;
	int64_t m_PlaytimeSeconds = 0;
	char m_aBestSkin[64] = "";
	int m_BestSkinUseCustomColor = 0;
	int m_BestSkinColorBody = 0;
	int m_BestSkinColorFeet = 0;
	int64_t m_UpdatedAt = 0;
};

struct SMapStatsSummary
{
	int m_MapId = -1;
	int m_PlayerId = -1;
	char m_aMap[128] = "";
	char m_aSha256[65] = "";
	bool m_HasBest = false;
	int m_BestTimeMs = 0;
	int m_Finishes = 0;
	int m_Attempts = 0;
	bool m_HasLast = false;
	int m_LastTimeMs = 0;
	int m_LastDiffMs = 0;
	int64_t m_LastFinishedAt = 0;
	int m_Freezes = 0;
	int m_Deaths = 0;
	int m_Saves = 0;
	int m_TimesSaved = 0;
	int64_t m_PlaytimeSeconds = 0;
	char m_aBestSkin[64] = "";
	int m_BestSkinUseCustomColor = 0;
	int m_BestSkinColorBody = 0;
	int m_BestSkinColorFeet = 0;
	int64_t m_UpdatedAt = 0;
};

struct SMapStatsRun
{
	int m_Id = -1;
	int m_MapId = -1;
	int m_Attempt = 0;
	int m_TimeMs = 0;
	bool m_HasPreviousBest = false;
	int m_PreviousBestMs = 0;
	int m_DiffMs = 0;
	int m_Result = 0;
	bool m_IsRecord = false;
	char m_aSkin[64] = "";
	int m_SkinUseCustomColor = 0;
	int m_SkinColorBody = 0;
	int m_SkinColorFeet = 0;
	int m_Freezes = 0;
	int m_Deaths = 0;
	int m_Saves = 0;
	int m_TimesSaved = 0;
	int64_t m_FinishedAt = 0;
	char m_aServer[64] = "";
};

struct SMapStatsDelta
{
	int m_Freezes = 0;
	int m_Deaths = 0;
	int m_Saves = 0;
	int m_TimesSaved = 0;
	int m_Attempts = 0;
	int64_t m_PlaytimeSeconds = 0;
};

struct SMapStatsFinishInput
{
	int m_MapId = -1;
	int m_PlayerId = -1;
	int m_TimeMs = 0;
	int m_Attempt = 0;
	int m_PendingFreezes = 0;
	int m_PendingDeaths = 0;
	int m_PendingSaves = 0;
	int m_PendingTimesSaved = 0;
	int m_RunFreezes = 0;
	int m_RunDeaths = 0;
	int m_RunSaves = 0;
	int m_RunTimesSaved = 0;
	int64_t m_PendingPlaytimeSeconds = 0;
	char m_aSkin[64] = "";
	int m_SkinUseCustomColor = 0;
	int m_SkinColorBody = 0;
	int m_SkinColorFeet = 0;
	int64_t m_FinishedAt = 0;
	char m_aServer[64] = "";
	char m_aMapSha256[65] = "";
};

struct SMapStatsFinishResult
{
	int m_Result = 0;
	bool m_IsRecord = false;
	bool m_HasPreviousBest = false;
	int m_PreviousBestMs = 0;
	int m_DiffMs = 0;
	int m_NewBestMs = 0;
	int m_RunId = -1;
	int m_Finishes = 0;
	int m_Attempts = 0;
};

struct SMapStatsOnlineCache
{
	char m_aPlayer[64] = "";
	int m_Rank = 0;
	int m_Points = 0;
	int m_LastFinishes = 0;
	int64_t m_FetchedAt = 0;
};

class CSaguasMapStatsDb
{
public:
	enum
	{
		RESULT_FIRST = 0,
		RESULT_RECORD = 1,
		RESULT_EQUAL = 2,
		RESULT_WORSE = 3,
	};

	CSaguasMapStatsDb() = default;
	~CSaguasMapStatsDb();

	CSaguasMapStatsDb(const CSaguasMapStatsDb &) = delete;
	CSaguasMapStatsDb &operator=(const CSaguasMapStatsDb &) = delete;

	bool Open(IStorage *pStorage);
	void Close();
	bool IsOpen() const { return m_Open; }
	const char *Error() const { return m_aError; }

	bool EnsureMapStats(const char *pMapName, const char *pMapSha256, const char *pPlayerName, int *pMapId, int *pPlayerId, SMapStatsData *pStats);
	bool FlushStats(int MapId, int PlayerId, const SMapStatsDelta &Delta);
	bool RecordFinish(const SMapStatsFinishInput &Input, SMapStatsFinishResult *pResult);
	bool LoadSummaries(const char *pPlayerName, std::vector<SMapStatsSummary> *pvOut);
	bool LoadRuns(int MapId, int PlayerId, std::vector<SMapStatsRun> *pvOut);
	bool LoadOnlineProfile(const char *pPlayerName, SMapStatsOnlineCache *pOut);
	bool SaveOnlineProfile(const SMapStatsOnlineCache &Entry);

private:
	CSqlite m_pDb;
	bool m_Open = false;
	char m_aError[256] = "";

	void SetError(const char *pMessage);
	void SetSqliteError(const char *pContext);
	bool Exec(const char *pSql);
	bool Begin();
	void Rollback();
	int FindOrCreatePlayerId(const char *pName, int64_t Now);
	int FindOrCreateMapId(const char *pName, const char *pSha256, int64_t Now);
	int LoadStatsRow(int MapId, int PlayerId, SMapStatsData *pOut);
};

#endif
