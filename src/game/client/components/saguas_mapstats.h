#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_MAPSTATS_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_MAPSTATS_H

#include "saguas_mapstats_db.h"
#include "saguas_mapstats_online.h"

#include <game/client/component.h>

#include <vector>

namespace SaguasMapStats
{
	enum
	{
		RESULT_FIRST = 0,
		RESULT_RECORD = 1,
		RESULT_EQUAL = 2,
		RESULT_WORSE = 3,
	};

	const char *ResultMessage(int Result);
	void FormatTimeMs(int64_t TimeMs, char *pBuffer, int BufferSize);
	void FormatDiffMs(int DiffMs, char *pBuffer, int BufferSize);
	void FormatSecondsMs(int64_t AbsMs, char *pBuffer, int BufferSize);
	void FormatDateTime(int64_t UnixTime, char *pBuffer, int BufferSize);
} // namespace SaguasMapStats

class CSaguasMapStats : public CComponent
{
public:
	CSaguasMapStats() = default;
	~CSaguasMapStats() override;

	int Sizeof() const override { return sizeof(*this); }

	void OnInit() override;
	void OnShutdown() override;
	void OnMapLoad() override;
	void OnReset() override;
	void OnNewSnapshot() override;
	void OnMessage(int MsgType, void *pRawMsg) override;
	void OnUpdate() override;
	void OnRender() override;
	bool OnInput(const IInput::CEvent &Event) override;

	bool IsEnabled() const;
	bool IsDbReady() const { return m_Db.IsOpen(); }
	const char *DbError() const { return m_Db.Error(); }
	const char *PlayerNameForUi() const;

	void RefreshSummaries();
	const std::vector<SMapStatsSummary> &Summaries() const { return m_vSummaries; }
	bool LoadRuns(int MapId);
	const std::vector<SMapStatsRun> &Runs() const { return m_vRuns; }
	int LoadedRunsMapId() const { return m_RunsMapId; }

	void LookupOfficial(const char *pPlayer, bool Force);
	void ResetOfficial();
	CSaguasMapStatsOnline &Online() { return m_Online; }
	const CSaguasMapStatsOnline &Online() const { return m_Online; }

	bool IsPopupActive() const { return m_PopupActive; }

private:
	bool EnsureDbOpen();
	void SetEnabled(bool Enabled);
	int LocalClientId() const;
	bool SessionEnsureInitialized();
	void CloseSessionRuntime();
	void FlushSession();
	int64_t ConsumePlaytimeDelta();
	void ProcessKill(int Victim, int LocalId);
	void CommitFinish(int TimeMs);
	void ShowPopup(const SMapStatsFinishResult &Result, const SMapStatsFinishInput &Input);
	void DismissPopup();
	void RenderPopup();

	CSaguasMapStatsDb m_Db;
	CSaguasMapStatsOnline m_Online;

	bool m_Enabled = true;
	bool m_DbOpenAttempted = false;

	char m_aMapName[128] = "";
	char m_aMapSha256[65] = "";
	bool m_HasMap = false;
	bool m_KeepMapOnReset = false;

	bool m_SessionInitialized = false;
	int m_MapId = -1;
	int m_PlayerId = -1;
	char m_aPlayerName[64] = "";
	SMapStatsData m_Stats;

	int m_Attempts = 0;
	int m_CurrentAttempt = 0;
	bool m_WasRaceRunning = false;
	bool m_WasFrozen = false;
	bool m_SnapshotBaselineDone = false;

	int m_PendingFreezes = 0;
	int m_PendingDeaths = 0;
	int m_PendingSaves = 0;
	int m_PendingTimesSaved = 0;
	int m_RunFreezes = 0;
	int m_RunDeaths = 0;
	int m_RunSaves = 0;
	int m_RunTimesSaved = 0;
	int64_t m_LastPlaytimeMark = 0;

	bool m_HasDdrTimeFallback = false;
	int m_DdrTimeCs = 0;
	int m_DdrTimeTick = 0;

	int m_LastFinishTimeMs = -1;
	int64_t m_LastFinishStamp = 0;

	bool m_PopupActive = false;
	int64_t m_PopupStartTime = 0;
	int m_PopupResult = 0;
	int m_PopupTimeMs = 0;
	bool m_PopupHasPreviousBest = false;
	int m_PopupPreviousBestMs = 0;
	int m_PopupDiffMs = 0;
	int m_PopupNewBestMs = 0;
	int m_PopupAttempt = 1;
	int m_PopupFreezes = 0;
	int m_PopupDeaths = 0;
	int m_PopupSaves = 0;
	char m_aPopupMap[128] = "";
	char m_aPopupPlayer[64] = "";
	char m_aPopupSkin[64] = "";
	int m_PopupSkinUseCustomColor = 0;
	int m_PopupSkinColorBody = 0;
	int m_PopupSkinColorFeet = 0;

	std::vector<SMapStatsSummary> m_vSummaries;
	std::vector<SMapStatsRun> m_vRuns;
	int m_RunsMapId = -1;
};

#endif
