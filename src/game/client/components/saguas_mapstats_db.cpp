#include "saguas_mapstats_db.h"

#include <base/log.h>
#include <base/str.h>

#include <engine/storage.h>

#include <sqlite3.h>

#include <ctime>

namespace
{
	const char *ColumnText(sqlite3_stmt *pStmt, int Col)
	{
		const unsigned char *pText = sqlite3_column_text(pStmt, Col);
		return pText != nullptr ? (const char *)pText : "";
	}

	bool ColumnBoolNull(sqlite3_stmt *pStmt, int Col)
	{
		return sqlite3_column_type(pStmt, Col) != SQLITE_NULL;
	}

	void BindText(sqlite3_stmt *pStmt, int Index, const char *pText)
	{
		sqlite3_bind_text(pStmt, Index, pText != nullptr ? pText : "", -1, SQLITE_TRANSIENT);
	}

	const char *s_pSchema =
		"CREATE TABLE IF NOT EXISTS players ("
		" id INTEGER PRIMARY KEY AUTOINCREMENT,"
		" name TEXT NOT NULL COLLATE NOCASE UNIQUE,"
		" created_at INTEGER NOT NULL"
		");"
		"CREATE TABLE IF NOT EXISTS maps ("
		" id INTEGER PRIMARY KEY AUTOINCREMENT,"
		" name TEXT NOT NULL COLLATE NOCASE UNIQUE,"
		" sha256 TEXT NOT NULL DEFAULT '',"
		" created_at INTEGER NOT NULL,"
		" last_seen_at INTEGER NOT NULL"
		");"
		"CREATE TABLE IF NOT EXISTS map_stats ("
		" id INTEGER PRIMARY KEY AUTOINCREMENT,"
		" map_id INTEGER NOT NULL REFERENCES maps(id) ON DELETE CASCADE,"
		" player_id INTEGER NOT NULL REFERENCES players(id) ON DELETE CASCADE,"
		" best_time_ms INTEGER,"
		" best_run_id INTEGER,"
		" finishes INTEGER NOT NULL DEFAULT 0,"
		" attempts INTEGER NOT NULL DEFAULT 0,"
		" last_time_ms INTEGER,"
		" last_diff_ms INTEGER,"
		" last_finished_at INTEGER,"
		" freezes INTEGER NOT NULL DEFAULT 0,"
		" deaths INTEGER NOT NULL DEFAULT 0,"
		" saves INTEGER NOT NULL DEFAULT 0,"
		" times_saved INTEGER NOT NULL DEFAULT 0,"
		" playtime_seconds INTEGER NOT NULL DEFAULT 0,"
		" best_skin_name TEXT NOT NULL DEFAULT '',"
		" best_skin_use_custom_color INTEGER NOT NULL DEFAULT 0,"
		" best_skin_color_body INTEGER NOT NULL DEFAULT 0,"
		" best_skin_color_feet INTEGER NOT NULL DEFAULT 0,"
		" updated_at INTEGER NOT NULL DEFAULT 0,"
		" UNIQUE(map_id, player_id)"
		");"
		"CREATE TABLE IF NOT EXISTS runs ("
		" id INTEGER PRIMARY KEY AUTOINCREMENT,"
		" map_id INTEGER NOT NULL REFERENCES maps(id) ON DELETE CASCADE,"
		" player_id INTEGER NOT NULL REFERENCES players(id) ON DELETE CASCADE,"
		" attempt INTEGER NOT NULL,"
		" time_ms INTEGER NOT NULL,"
		" previous_best_ms INTEGER,"
		" diff_ms INTEGER,"
		" result INTEGER NOT NULL,"
		" is_record INTEGER NOT NULL DEFAULT 0,"
		" skin_name TEXT NOT NULL DEFAULT '',"
		" skin_use_custom_color INTEGER NOT NULL DEFAULT 0,"
		" skin_color_body INTEGER NOT NULL DEFAULT 0,"
		" skin_color_feet INTEGER NOT NULL DEFAULT 0,"
		" freezes INTEGER NOT NULL DEFAULT 0,"
		" deaths INTEGER NOT NULL DEFAULT 0,"
		" saves INTEGER NOT NULL DEFAULT 0,"
		" times_saved INTEGER NOT NULL DEFAULT 0,"
		" finished_at INTEGER NOT NULL,"
		" server_addr TEXT NOT NULL DEFAULT '',"
		" map_sha256 TEXT NOT NULL DEFAULT '',"
		" online_synced INTEGER NOT NULL DEFAULT 0,"
		" UNIQUE(map_id, player_id, attempt)"
		");"
		"CREATE INDEX IF NOT EXISTS idx_runs_map_player_time ON runs(map_id, player_id, finished_at DESC, id DESC);"
		"CREATE TABLE IF NOT EXISTS online_cache ("
		" provider TEXT NOT NULL,"
		" player TEXT NOT NULL COLLATE NOCASE,"
		" rank INTEGER NOT NULL DEFAULT 0,"
		" points INTEGER NOT NULL DEFAULT 0,"
		" last_finishes INTEGER NOT NULL DEFAULT 0,"
		" fetched_at INTEGER NOT NULL,"
		" PRIMARY KEY(provider, player)"
		");";
} // namespace

CSaguasMapStatsDb::~CSaguasMapStatsDb()
{
	Close();
}

void CSaguasMapStatsDb::SetError(const char *pMessage)
{
	str_copy(m_aError, pMessage != nullptr ? pMessage : "unknown error", sizeof(m_aError));
	if(m_Open || m_pDb)
		log_error("saguas-mapstats", "%s", m_aError);
}

void CSaguasMapStatsDb::SetSqliteError(const char *pContext)
{
	if(m_pDb)
	{
		char aBuf[256];
		str_format(aBuf, sizeof(aBuf), "%s: %s", pContext, sqlite3_errmsg(m_pDb.get()));
		SetError(aBuf);
	}
	else
	{
		SetError(pContext);
	}
}

bool CSaguasMapStatsDb::Exec(const char *pSql)
{
	if(!m_pDb)
	{
		SetError("database is not open");
		return false;
	}
	char *pError = nullptr;
	const int Result = sqlite3_exec(m_pDb.get(), pSql, nullptr, nullptr, &pError);
	if(Result != SQLITE_OK)
	{
		char aBuf[256];
		str_format(aBuf, sizeof(aBuf), "sqlite error: %s", pError != nullptr ? pError : sqlite3_errmsg(m_pDb.get()));
		if(pError != nullptr)
			sqlite3_free(pError);
		SetError(aBuf);
		return false;
	}
	return true;
}

bool CSaguasMapStatsDb::Begin()
{
	return Exec("BEGIN IMMEDIATE");
}

void CSaguasMapStatsDb::Rollback()
{
	if(m_pDb)
		sqlite3_exec(m_pDb.get(), "ROLLBACK", nullptr, nullptr, nullptr);
}

bool CSaguasMapStatsDb::Open(IStorage *pStorage)
{
	if(m_Open)
		return true;
	if(pStorage == nullptr)
	{
		SetError("storage unavailable");
		return false;
	}

	pStorage->CreateFolder("saguas", IStorage::TYPE_SAVE);
	m_pDb = SqliteOpen(pStorage, "saguas/mapstats.sqlite3");
	if(!m_pDb)
	{
		SetError("could not open saguas/mapstats.sqlite3");
		return false;
	}

	if(!Exec("PRAGMA foreign_keys = ON") || !Exec("PRAGMA busy_timeout = 5000"))
	{
		Close();
		return false;
	}

	int Version = 0;
	{
		sqlite3_stmt *pStmt = nullptr;
		if(sqlite3_prepare_v2(m_pDb.get(), "PRAGMA user_version", -1, &pStmt, nullptr) == SQLITE_OK)
		{
			if(sqlite3_step(pStmt) == SQLITE_ROW)
				Version = sqlite3_column_int(pStmt, 0);
			sqlite3_finalize(pStmt);
		}
	}
	if(Version > 1)
	{
		SetError("unsupported map stats database version");
		Close();
		return false;
	}
	if(Version == 0)
	{
		if(!Begin())
		{
			Close();
			return false;
		}
		if(!Exec(s_pSchema) || !Exec("PRAGMA user_version = 1"))
		{
			Rollback();
			Close();
			return false;
		}
		if(!Exec("COMMIT"))
		{
			Rollback();
			Close();
			return false;
		}
	}

	m_Open = true;
	m_aError[0] = '\0';
	return true;
}

void CSaguasMapStatsDb::Close()
{
	m_pDb.reset();
	m_Open = false;
}

int CSaguasMapStatsDb::FindOrCreatePlayerId(const char *pName, int64_t Now)
{
	CSqliteStmt pSelect = SqlitePrepare(m_pDb.get(), "SELECT id FROM players WHERE name = ? LIMIT 1");
	if(!pSelect)
	{
		SetSqliteError("prepare player select");
		return -1;
	}
	BindText(pSelect.get(), 1, pName);
	if(sqlite3_step(pSelect.get()) == SQLITE_ROW)
		return sqlite3_column_int(pSelect.get(), 0);
	pSelect.reset();

	CSqliteStmt pInsert = SqlitePrepare(m_pDb.get(), "INSERT INTO players(name, created_at) VALUES(?, ?)");
	if(!pInsert)
	{
		SetSqliteError("prepare player insert");
		return -1;
	}
	BindText(pInsert.get(), 1, pName);
	sqlite3_bind_int64(pInsert.get(), 2, Now);
	if(sqlite3_step(pInsert.get()) != SQLITE_DONE)
	{
		SetSqliteError("insert player");
		return -1;
	}
	return (int)sqlite3_last_insert_rowid(m_pDb.get());
}

int CSaguasMapStatsDb::FindOrCreateMapId(const char *pName, const char *pSha256, int64_t Now)
{
	CSqliteStmt pSelect = SqlitePrepare(m_pDb.get(), "SELECT id FROM maps WHERE name = ? LIMIT 1");
	if(!pSelect)
	{
		SetSqliteError("prepare map select");
		return -1;
	}
	BindText(pSelect.get(), 1, pName);
	if(sqlite3_step(pSelect.get()) == SQLITE_ROW)
	{
		const int Id = sqlite3_column_int(pSelect.get(), 0);
		pSelect.reset();
		CSqliteStmt pUpdate = SqlitePrepare(m_pDb.get(), "UPDATE maps SET last_seen_at = ?, sha256 = CASE WHEN ? <> '' THEN ? ELSE sha256 END WHERE id = ?");
		if(pUpdate)
		{
			sqlite3_bind_int64(pUpdate.get(), 1, Now);
			BindText(pUpdate.get(), 2, pSha256);
			BindText(pUpdate.get(), 3, pSha256);
			sqlite3_bind_int(pUpdate.get(), 4, Id);
			if(sqlite3_step(pUpdate.get()) != SQLITE_DONE)
				SetSqliteError("update map");
		}
		return Id;
	}
	pSelect.reset();

	CSqliteStmt pInsert = SqlitePrepare(m_pDb.get(), "INSERT INTO maps(name, sha256, created_at, last_seen_at) VALUES(?, ?, ?, ?)");
	if(!pInsert)
	{
		SetSqliteError("prepare map insert");
		return -1;
	}
	BindText(pInsert.get(), 1, pName);
	BindText(pInsert.get(), 2, pSha256);
	sqlite3_bind_int64(pInsert.get(), 3, Now);
	sqlite3_bind_int64(pInsert.get(), 4, Now);
	if(sqlite3_step(pInsert.get()) != SQLITE_DONE)
	{
		SetSqliteError("insert map");
		return -1;
	}
	return (int)sqlite3_last_insert_rowid(m_pDb.get());
}

int CSaguasMapStatsDb::LoadStatsRow(int MapId, int PlayerId, SMapStatsData *pOut)
{
	CSqliteStmt pStmt = SqlitePrepare(m_pDb.get(),
		"SELECT map_id, player_id, best_time_ms, best_run_id, finishes, attempts,"
		" last_time_ms, last_diff_ms, last_finished_at, freezes, deaths, saves, times_saved,"
		" playtime_seconds, best_skin_name, best_skin_use_custom_color, best_skin_color_body,"
		" best_skin_color_feet, updated_at"
		" FROM map_stats WHERE map_id = ? AND player_id = ? LIMIT 1");
	if(!pStmt)
	{
		SetSqliteError("prepare stats select");
		return -1;
	}
	sqlite3_bind_int(pStmt.get(), 1, MapId);
	sqlite3_bind_int(pStmt.get(), 2, PlayerId);
	const int Step = sqlite3_step(pStmt.get());
	if(Step == SQLITE_DONE)
		return 0;
	if(Step != SQLITE_ROW)
	{
		SetSqliteError("select stats");
		return -1;
	}

	SMapStatsData Stats;
	Stats.m_MapId = sqlite3_column_int(pStmt.get(), 0);
	Stats.m_PlayerId = sqlite3_column_int(pStmt.get(), 1);
	Stats.m_HasBest = ColumnBoolNull(pStmt.get(), 2);
	Stats.m_BestTimeMs = Stats.m_HasBest ? sqlite3_column_int(pStmt.get(), 2) : 0;
	Stats.m_BestRunId = ColumnBoolNull(pStmt.get(), 3) ? sqlite3_column_int(pStmt.get(), 3) : -1;
	Stats.m_Finishes = sqlite3_column_int(pStmt.get(), 4);
	Stats.m_Attempts = sqlite3_column_int(pStmt.get(), 5);
	Stats.m_HasLast = ColumnBoolNull(pStmt.get(), 6);
	Stats.m_LastTimeMs = Stats.m_HasLast ? sqlite3_column_int(pStmt.get(), 6) : 0;
	Stats.m_LastDiffMs = ColumnBoolNull(pStmt.get(), 7) ? sqlite3_column_int(pStmt.get(), 7) : 0;
	Stats.m_LastFinishedAt = ColumnBoolNull(pStmt.get(), 8) ? sqlite3_column_int64(pStmt.get(), 8) : 0;
	Stats.m_Freezes = sqlite3_column_int(pStmt.get(), 9);
	Stats.m_Deaths = sqlite3_column_int(pStmt.get(), 10);
	Stats.m_Saves = sqlite3_column_int(pStmt.get(), 11);
	Stats.m_TimesSaved = sqlite3_column_int(pStmt.get(), 12);
	Stats.m_PlaytimeSeconds = sqlite3_column_int64(pStmt.get(), 13);
	str_copy(Stats.m_aBestSkin, ColumnText(pStmt.get(), 14), sizeof(Stats.m_aBestSkin));
	Stats.m_BestSkinUseCustomColor = sqlite3_column_int(pStmt.get(), 15);
	Stats.m_BestSkinColorBody = sqlite3_column_int(pStmt.get(), 16);
	Stats.m_BestSkinColorFeet = sqlite3_column_int(pStmt.get(), 17);
	Stats.m_UpdatedAt = sqlite3_column_int64(pStmt.get(), 18);
	*pOut = Stats;
	return 1;
}

bool CSaguasMapStatsDb::EnsureMapStats(const char *pMapName, const char *pMapSha256, const char *pPlayerName, int *pMapId, int *pPlayerId, SMapStatsData *pStats)
{
	if(!m_Open || pMapName == nullptr || pMapName[0] == '\0' || pPlayerName == nullptr || pPlayerName[0] == '\0')
		return false;

	const int64_t Now = (int64_t)time(nullptr);
	if(!Begin())
		return false;

	const int PlayerId = FindOrCreatePlayerId(pPlayerName, Now);
	if(PlayerId < 0)
	{
		Rollback();
		return false;
	}
	const int MapId = FindOrCreateMapId(pMapName, pMapSha256 != nullptr ? pMapSha256 : "", Now);
	if(MapId < 0)
	{
		Rollback();
		return false;
	}

	SMapStatsData Stats;
	int Found = LoadStatsRow(MapId, PlayerId, &Stats);
	if(Found < 0)
	{
		Rollback();
		return false;
	}
	if(Found == 0)
	{
		CSqliteStmt pInsert = SqlitePrepare(m_pDb.get(), "INSERT INTO map_stats(map_id, player_id, updated_at) VALUES(?, ?, ?)");
		if(!pInsert)
		{
			SetSqliteError("prepare stats insert");
			Rollback();
			return false;
		}
		sqlite3_bind_int(pInsert.get(), 1, MapId);
		sqlite3_bind_int(pInsert.get(), 2, PlayerId);
		sqlite3_bind_int64(pInsert.get(), 3, Now);
		if(sqlite3_step(pInsert.get()) != SQLITE_DONE)
		{
			SetSqliteError("insert stats");
			Rollback();
			return false;
		}
		Found = LoadStatsRow(MapId, PlayerId, &Stats);
		if(Found != 1)
		{
			if(Found == 0)
				SetError("stats row missing after insert");
			Rollback();
			return false;
		}
	}

	if(!Exec("COMMIT"))
	{
		Rollback();
		return false;
	}

	if(pMapId != nullptr)
		*pMapId = MapId;
	if(pPlayerId != nullptr)
		*pPlayerId = PlayerId;
	if(pStats != nullptr)
		*pStats = Stats;
	return true;
}

bool CSaguasMapStatsDb::FlushStats(int MapId, int PlayerId, const SMapStatsDelta &Delta)
{
	if(!m_Open)
		return false;
	if(Delta.m_Freezes == 0 && Delta.m_Deaths == 0 && Delta.m_Saves == 0 && Delta.m_TimesSaved == 0 && Delta.m_Attempts == 0 && Delta.m_PlaytimeSeconds == 0)
		return true;

	CSqliteStmt pStmt = SqlitePrepare(m_pDb.get(),
		"UPDATE map_stats SET freezes = freezes + ?, deaths = deaths + ?, saves = saves + ?,"
		" times_saved = times_saved + ?, playtime_seconds = playtime_seconds + ?,"
		" attempts = MAX(attempts, ?), updated_at = ?"
		" WHERE map_id = ? AND player_id = ?");
	if(!pStmt)
	{
		SetSqliteError("prepare stats flush");
		return false;
	}
	const int64_t Now = (int64_t)time(nullptr);
	sqlite3_bind_int(pStmt.get(), 1, Delta.m_Freezes);
	sqlite3_bind_int(pStmt.get(), 2, Delta.m_Deaths);
	sqlite3_bind_int(pStmt.get(), 3, Delta.m_Saves);
	sqlite3_bind_int(pStmt.get(), 4, Delta.m_TimesSaved);
	sqlite3_bind_int64(pStmt.get(), 5, Delta.m_PlaytimeSeconds);
	sqlite3_bind_int(pStmt.get(), 6, Delta.m_Attempts);
	sqlite3_bind_int64(pStmt.get(), 7, Now);
	sqlite3_bind_int(pStmt.get(), 8, MapId);
	sqlite3_bind_int(pStmt.get(), 9, PlayerId);
	if(sqlite3_step(pStmt.get()) != SQLITE_DONE)
	{
		SetSqliteError("flush stats");
		return false;
	}
	if(sqlite3_changes(m_pDb.get()) == 0)
	{
		SetError("flush stats affected no rows");
		return false;
	}
	return true;
}

bool CSaguasMapStatsDb::RecordFinish(const SMapStatsFinishInput &Input, SMapStatsFinishResult *pResult)
{
	if(!m_Open || Input.m_TimeMs < 0)
		return false;

	if(!Begin())
		return false;

	SMapStatsData Stats;
	const int Found = LoadStatsRow(Input.m_MapId, Input.m_PlayerId, &Stats);
	if(Found != 1)
	{
		if(Found == 0)
			SetError("stats row missing before finish");
		Rollback();
		return false;
	}

	int Result = RESULT_WORSE;
	bool IsRecord = false;
	int PreviousBestMs = 0;
	int NewBestMs = 0;
	int DiffMs = 0;
	const bool HasPrevious = Stats.m_HasBest;
	if(!HasPrevious)
	{
		Result = RESULT_FIRST;
		IsRecord = true;
		NewBestMs = Input.m_TimeMs;
		DiffMs = 0;
	}
	else
	{
		PreviousBestMs = Stats.m_BestTimeMs;
		DiffMs = Input.m_TimeMs - PreviousBestMs;
		if(Input.m_TimeMs < PreviousBestMs)
		{
			Result = RESULT_RECORD;
			IsRecord = true;
			NewBestMs = Input.m_TimeMs;
		}
		else if(Input.m_TimeMs == PreviousBestMs)
		{
			Result = RESULT_EQUAL;
			IsRecord = false;
			NewBestMs = PreviousBestMs;
		}
		else
		{
			Result = RESULT_WORSE;
			IsRecord = false;
			NewBestMs = PreviousBestMs;
		}
	}

	const int64_t FinishedAt = Input.m_FinishedAt > 0 ? Input.m_FinishedAt : (int64_t)time(nullptr);

	// Insert the run row first so the best run id can reference it.
	CSqliteStmt pInsertRun = SqlitePrepare(m_pDb.get(),
		"INSERT INTO runs(map_id, player_id, attempt, time_ms, previous_best_ms, diff_ms, result, is_record,"
		" skin_name, skin_use_custom_color, skin_color_body, skin_color_feet,"
		" freezes, deaths, saves, times_saved, finished_at, server_addr, map_sha256, online_synced)"
		" VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0)");
	if(!pInsertRun)
	{
		SetSqliteError("prepare run insert");
		Rollback();
		return false;
	}
	sqlite3_bind_int(pInsertRun.get(), 1, Input.m_MapId);
	sqlite3_bind_int(pInsertRun.get(), 2, Input.m_PlayerId);
	sqlite3_bind_int(pInsertRun.get(), 3, Input.m_Attempt);
	sqlite3_bind_int(pInsertRun.get(), 4, Input.m_TimeMs);
	if(HasPrevious)
		sqlite3_bind_int(pInsertRun.get(), 5, PreviousBestMs);
	else
		sqlite3_bind_null(pInsertRun.get(), 5);
	if(HasPrevious)
		sqlite3_bind_int(pInsertRun.get(), 6, DiffMs);
	else
		sqlite3_bind_null(pInsertRun.get(), 6);
	sqlite3_bind_int(pInsertRun.get(), 7, Result);
	sqlite3_bind_int(pInsertRun.get(), 8, IsRecord ? 1 : 0);
	BindText(pInsertRun.get(), 9, Input.m_aSkin);
	sqlite3_bind_int(pInsertRun.get(), 10, Input.m_SkinUseCustomColor);
	sqlite3_bind_int(pInsertRun.get(), 11, Input.m_SkinColorBody);
	sqlite3_bind_int(pInsertRun.get(), 12, Input.m_SkinColorFeet);
	sqlite3_bind_int(pInsertRun.get(), 13, Input.m_RunFreezes);
	sqlite3_bind_int(pInsertRun.get(), 14, Input.m_RunDeaths);
	sqlite3_bind_int(pInsertRun.get(), 15, Input.m_RunSaves);
	sqlite3_bind_int(pInsertRun.get(), 16, Input.m_RunTimesSaved);
	sqlite3_bind_int64(pInsertRun.get(), 17, FinishedAt);
	BindText(pInsertRun.get(), 18, Input.m_aServer);
	BindText(pInsertRun.get(), 19, Input.m_aMapSha256);
	if(sqlite3_step(pInsertRun.get()) != SQLITE_DONE)
	{
		SetSqliteError("insert run");
		Rollback();
		return false;
	}
	const int RunId = (int)sqlite3_last_insert_rowid(m_pDb.get());
	pInsertRun.reset();

	int Finishes = Stats.m_Finishes + 1;
	int Attempts = Input.m_Attempt > Stats.m_Attempts ? Input.m_Attempt : Stats.m_Attempts;
	const int Freezes = Stats.m_Freezes + Input.m_PendingFreezes;
	const int Deaths = Stats.m_Deaths + Input.m_PendingDeaths;
	const int Saves = Stats.m_Saves + Input.m_PendingSaves;
	const int TimesSaved = Stats.m_TimesSaved + Input.m_PendingTimesSaved;
	const int64_t Playtime = Stats.m_PlaytimeSeconds + Input.m_PendingPlaytimeSeconds;
	const int BestRunId = IsRecord ? RunId : Stats.m_BestRunId;
	const char *pBestSkin = IsRecord ? Input.m_aSkin : Stats.m_aBestSkin;
	const int BestSkinUseCustomColor = IsRecord ? Input.m_SkinUseCustomColor : Stats.m_BestSkinUseCustomColor;
	const int BestSkinColorBody = IsRecord ? Input.m_SkinColorBody : Stats.m_BestSkinColorBody;
	const int BestSkinColorFeet = IsRecord ? Input.m_SkinColorFeet : Stats.m_BestSkinColorFeet;

	CSqliteStmt pUpdate = SqlitePrepare(m_pDb.get(),
		"UPDATE map_stats SET best_time_ms = ?, best_run_id = ?, finishes = ?, attempts = ?,"
		" last_time_ms = ?, last_diff_ms = ?, last_finished_at = ?, freezes = ?, deaths = ?,"
		" saves = ?, times_saved = ?, playtime_seconds = ?, best_skin_name = ?,"
		" best_skin_use_custom_color = ?, best_skin_color_body = ?, best_skin_color_feet = ?,"
		" updated_at = ? WHERE map_id = ? AND player_id = ?");
	if(!pUpdate)
	{
		SetSqliteError("prepare stats update");
		Rollback();
		return false;
	}
	sqlite3_bind_int(pUpdate.get(), 1, NewBestMs);
	sqlite3_bind_int(pUpdate.get(), 2, BestRunId);
	sqlite3_bind_int(pUpdate.get(), 3, Finishes);
	sqlite3_bind_int(pUpdate.get(), 4, Attempts);
	sqlite3_bind_int(pUpdate.get(), 5, Input.m_TimeMs);
	sqlite3_bind_int(pUpdate.get(), 6, Input.m_TimeMs - NewBestMs);
	sqlite3_bind_int64(pUpdate.get(), 7, FinishedAt);
	sqlite3_bind_int(pUpdate.get(), 8, Freezes);
	sqlite3_bind_int(pUpdate.get(), 9, Deaths);
	sqlite3_bind_int(pUpdate.get(), 10, Saves);
	sqlite3_bind_int(pUpdate.get(), 11, TimesSaved);
	sqlite3_bind_int64(pUpdate.get(), 12, Playtime);
	BindText(pUpdate.get(), 13, pBestSkin);
	sqlite3_bind_int(pUpdate.get(), 14, BestSkinUseCustomColor);
	sqlite3_bind_int(pUpdate.get(), 15, BestSkinColorBody);
	sqlite3_bind_int(pUpdate.get(), 16, BestSkinColorFeet);
	sqlite3_bind_int64(pUpdate.get(), 17, FinishedAt);
	sqlite3_bind_int(pUpdate.get(), 18, Input.m_MapId);
	sqlite3_bind_int(pUpdate.get(), 19, Input.m_PlayerId);
	if(sqlite3_step(pUpdate.get()) != SQLITE_DONE)
	{
		SetSqliteError("update stats after finish");
		Rollback();
		return false;
	}
	pUpdate.reset();

	if(!Exec("COMMIT"))
	{
		Rollback();
		return false;
	}

	if(pResult != nullptr)
	{
		SMapStatsFinishResult Out;
		Out.m_Result = Result;
		Out.m_IsRecord = IsRecord;
		Out.m_HasPreviousBest = HasPrevious;
		Out.m_PreviousBestMs = PreviousBestMs;
		Out.m_DiffMs = DiffMs;
		Out.m_NewBestMs = NewBestMs;
		Out.m_RunId = RunId;
		Out.m_Finishes = Finishes;
		Out.m_Attempts = Attempts;
		*pResult = Out;
	}
	return true;
}

bool CSaguasMapStatsDb::LoadSummaries(const char *pPlayerName, std::vector<SMapStatsSummary> *pvOut)
{
	if(pvOut == nullptr)
		return false;
	pvOut->clear();
	if(!m_Open || pPlayerName == nullptr || pPlayerName[0] == '\0')
		return m_Open;

	CSqliteStmt pStmt = SqlitePrepare(m_pDb.get(),
		"SELECT m.id, s.player_id, m.name, m.sha256, s.best_time_ms, s.finishes, s.attempts,"
		" s.last_time_ms, s.last_diff_ms, s.last_finished_at, s.freezes, s.deaths, s.saves, s.times_saved,"
		" s.playtime_seconds, s.best_skin_name, s.best_skin_use_custom_color, s.best_skin_color_body,"
		" s.best_skin_color_feet, s.updated_at"
		" FROM map_stats s JOIN maps m ON m.id = s.map_id JOIN players p ON p.id = s.player_id"
		" WHERE p.name = ? COLLATE NOCASE"
		" ORDER BY COALESCE(s.last_finished_at, s.updated_at) DESC, m.name COLLATE NOCASE ASC");
	if(!pStmt)
	{
		SetSqliteError("prepare summaries");
		return false;
	}
	BindText(pStmt.get(), 1, pPlayerName);
	int Step;
	while((Step = sqlite3_step(pStmt.get())) == SQLITE_ROW)
	{
		SMapStatsSummary Row;
		Row.m_MapId = sqlite3_column_int(pStmt.get(), 0);
		Row.m_PlayerId = sqlite3_column_int(pStmt.get(), 1);
		str_copy(Row.m_aMap, ColumnText(pStmt.get(), 2), sizeof(Row.m_aMap));
		str_copy(Row.m_aSha256, ColumnText(pStmt.get(), 3), sizeof(Row.m_aSha256));
		Row.m_HasBest = ColumnBoolNull(pStmt.get(), 4);
		Row.m_BestTimeMs = Row.m_HasBest ? sqlite3_column_int(pStmt.get(), 4) : 0;
		Row.m_Finishes = sqlite3_column_int(pStmt.get(), 5);
		Row.m_Attempts = sqlite3_column_int(pStmt.get(), 6);
		Row.m_HasLast = ColumnBoolNull(pStmt.get(), 7);
		Row.m_LastTimeMs = Row.m_HasLast ? sqlite3_column_int(pStmt.get(), 7) : 0;
		Row.m_LastDiffMs = ColumnBoolNull(pStmt.get(), 8) ? sqlite3_column_int(pStmt.get(), 8) : 0;
		Row.m_LastFinishedAt = ColumnBoolNull(pStmt.get(), 9) ? sqlite3_column_int64(pStmt.get(), 9) : 0;
		Row.m_Freezes = sqlite3_column_int(pStmt.get(), 10);
		Row.m_Deaths = sqlite3_column_int(pStmt.get(), 11);
		Row.m_Saves = sqlite3_column_int(pStmt.get(), 12);
		Row.m_TimesSaved = sqlite3_column_int(pStmt.get(), 13);
		Row.m_PlaytimeSeconds = sqlite3_column_int64(pStmt.get(), 14);
		str_copy(Row.m_aBestSkin, ColumnText(pStmt.get(), 15), sizeof(Row.m_aBestSkin));
		Row.m_BestSkinUseCustomColor = sqlite3_column_int(pStmt.get(), 16);
		Row.m_BestSkinColorBody = sqlite3_column_int(pStmt.get(), 17);
		Row.m_BestSkinColorFeet = sqlite3_column_int(pStmt.get(), 18);
		Row.m_UpdatedAt = sqlite3_column_int64(pStmt.get(), 19);
		pvOut->push_back(Row);
	}
	if(Step != SQLITE_DONE)
	{
		SetSqliteError("read summaries");
		return false;
	}
	return true;
}

bool CSaguasMapStatsDb::LoadRuns(int MapId, int PlayerId, std::vector<SMapStatsRun> *pvOut)
{
	if(pvOut == nullptr)
		return false;
	pvOut->clear();
	if(!m_Open)
		return false;

	CSqliteStmt pStmt = SqlitePrepare(m_pDb.get(),
		"SELECT id, map_id, attempt, time_ms, previous_best_ms, diff_ms, result, is_record,"
		" skin_name, skin_use_custom_color, skin_color_body, skin_color_feet,"
		" freezes, deaths, saves, times_saved, finished_at, server_addr"
		" FROM runs WHERE map_id = ? AND player_id = ? ORDER BY finished_at DESC, id DESC");
	if(!pStmt)
	{
		SetSqliteError("prepare runs");
		return false;
	}
	sqlite3_bind_int(pStmt.get(), 1, MapId);
	sqlite3_bind_int(pStmt.get(), 2, PlayerId);
	int Step;
	while((Step = sqlite3_step(pStmt.get())) == SQLITE_ROW)
	{
		SMapStatsRun Run;
		Run.m_Id = sqlite3_column_int(pStmt.get(), 0);
		Run.m_MapId = sqlite3_column_int(pStmt.get(), 1);
		Run.m_Attempt = sqlite3_column_int(pStmt.get(), 2);
		Run.m_TimeMs = sqlite3_column_int(pStmt.get(), 3);
		Run.m_HasPreviousBest = ColumnBoolNull(pStmt.get(), 4);
		Run.m_PreviousBestMs = Run.m_HasPreviousBest ? sqlite3_column_int(pStmt.get(), 4) : 0;
		Run.m_DiffMs = ColumnBoolNull(pStmt.get(), 5) ? sqlite3_column_int(pStmt.get(), 5) : 0;
		Run.m_Result = sqlite3_column_int(pStmt.get(), 6);
		Run.m_IsRecord = sqlite3_column_int(pStmt.get(), 7) != 0;
		str_copy(Run.m_aSkin, ColumnText(pStmt.get(), 8), sizeof(Run.m_aSkin));
		Run.m_SkinUseCustomColor = sqlite3_column_int(pStmt.get(), 9);
		Run.m_SkinColorBody = sqlite3_column_int(pStmt.get(), 10);
		Run.m_SkinColorFeet = sqlite3_column_int(pStmt.get(), 11);
		Run.m_Freezes = sqlite3_column_int(pStmt.get(), 12);
		Run.m_Deaths = sqlite3_column_int(pStmt.get(), 13);
		Run.m_Saves = sqlite3_column_int(pStmt.get(), 14);
		Run.m_TimesSaved = sqlite3_column_int(pStmt.get(), 15);
		Run.m_FinishedAt = sqlite3_column_int64(pStmt.get(), 16);
		str_copy(Run.m_aServer, ColumnText(pStmt.get(), 17), sizeof(Run.m_aServer));
		pvOut->push_back(Run);
	}
	if(Step != SQLITE_DONE)
	{
		SetSqliteError("read runs");
		return false;
	}
	return true;
}

bool CSaguasMapStatsDb::LoadOnlineProfile(const char *pPlayerName, SMapStatsOnlineCache *pOut)
{
	if(pOut == nullptr)
		return false;
	*pOut = SMapStatsOnlineCache{};
	if(!m_Open || pPlayerName == nullptr || pPlayerName[0] == '\0')
		return false;

	CSqliteStmt pStmt = SqlitePrepare(m_pDb.get(),
		"SELECT player, rank, points, last_finishes, fetched_at FROM online_cache"
		" WHERE provider = 'ddnet' AND player = ? COLLATE NOCASE LIMIT 1");
	if(!pStmt)
		return false;
	BindText(pStmt.get(), 1, pPlayerName);
	if(sqlite3_step(pStmt.get()) != SQLITE_ROW)
		return false;
	str_copy(pOut->m_aPlayer, ColumnText(pStmt.get(), 0), sizeof(pOut->m_aPlayer));
	pOut->m_Rank = sqlite3_column_int(pStmt.get(), 1);
	pOut->m_Points = sqlite3_column_int(pStmt.get(), 2);
	pOut->m_LastFinishes = sqlite3_column_int(pStmt.get(), 3);
	pOut->m_FetchedAt = sqlite3_column_int64(pStmt.get(), 4);
	return true;
}

bool CSaguasMapStatsDb::SaveOnlineProfile(const SMapStatsOnlineCache &Entry)
{
	if(!m_Open || Entry.m_aPlayer[0] == '\0')
		return false;
	CSqliteStmt pStmt = SqlitePrepare(m_pDb.get(),
		"INSERT INTO online_cache(provider, player, rank, points, last_finishes, fetched_at)"
		" VALUES('ddnet', ?, ?, ?, ?, ?)"
		" ON CONFLICT(provider, player) DO UPDATE SET rank = excluded.rank, points = excluded.points,"
		" last_finishes = excluded.last_finishes, fetched_at = excluded.fetched_at");
	if(!pStmt)
	{
		SetSqliteError("prepare online cache save");
		return false;
	}
	BindText(pStmt.get(), 1, Entry.m_aPlayer);
	sqlite3_bind_int(pStmt.get(), 2, Entry.m_Rank);
	sqlite3_bind_int(pStmt.get(), 3, Entry.m_Points);
	sqlite3_bind_int(pStmt.get(), 4, Entry.m_LastFinishes);
	sqlite3_bind_int64(pStmt.get(), 5, Entry.m_FetchedAt);
	if(sqlite3_step(pStmt.get()) != SQLITE_DONE)
	{
		SetSqliteError("save online cache");
		return false;
	}
	return true;
}
