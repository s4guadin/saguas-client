/* Saguas MAP STATS: map identification, event tracking, personal records,
 * skin capture and completion screen. Storage is handled by saguas_mapstats_db. */

#include "saguas_mapstats.h"

#include <base/hash.h>
#include <base/log.h>
#include <base/math.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/input.h>
#include <engine/keys.h>
#include <engine/map.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/protocol.h>

#include <game/client/components/menus.h>
#include <game/client/components/menus_style.h>
#include <game/client/gameclient.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>

namespace SaguasMapStats
{
	const char *ResultMessage(int Result)
	{
		switch(Result)
		{
		case RESULT_FIRST: return "PARABÉNS! SEU PRIMEIRO RECORDE NESTE MAPA!";
		case RESULT_RECORD: return "PARABÉNS! VOCÊ SUPEROU SEU RECORDE!";
		case RESULT_EQUAL: return "INCRÍVEL! VOCÊ IGUALOU SEU RECORDE!";
		default: return "AINDA TEM O QUE MELHORAR! CONTINUE TENTANDO!";
		}
	}

	void FormatTimeMs(int64_t TimeMs, char *pBuffer, int BufferSize)
	{
		if(pBuffer == nullptr || BufferSize <= 0)
			return;
		if(TimeMs < 0)
			TimeMs = 0;
		const int64_t Hours = TimeMs / 3600000;
		const int64_t Minutes = (TimeMs / 60000) % 60;
		const int64_t Seconds = (TimeMs / 1000) % 60;
		const int64_t Millis = TimeMs % 1000;
		if(Hours > 0)
			str_format(pBuffer, BufferSize, "%lld:%02lld:%02lld.%03lld", (long long)Hours, (long long)Minutes, (long long)Seconds, (long long)Millis);
		else
			str_format(pBuffer, BufferSize, "%02lld:%02lld.%03lld", (long long)Minutes, (long long)Seconds, (long long)Millis);
	}

	void FormatSecondsMs(int64_t AbsMs, char *pBuffer, int BufferSize)
	{
		if(pBuffer == nullptr || BufferSize <= 0)
			return;
		if(AbsMs < 0)
			AbsMs = -AbsMs;
		if(AbsMs >= 60000)
		{
			const int64_t Minutes = AbsMs / 60000;
			const int64_t Seconds = (AbsMs / 1000) % 60;
			const int64_t Millis = AbsMs % 1000;
			str_format(pBuffer, BufferSize, "%lld:%02lld.%03lld", (long long)Minutes, (long long)Seconds, (long long)Millis);
		}
		else
		{
			str_format(pBuffer, BufferSize, "%lld.%03lld s", (long long)(AbsMs / 1000), (long long)(AbsMs % 1000));
		}
	}

	void FormatDiffMs(int DiffMs, char *pBuffer, int BufferSize)
	{
		if(pBuffer == nullptr || BufferSize <= 0)
			return;
		if(DiffMs == 0)
		{
			str_copy(pBuffer, "0.000 s", BufferSize);
			return;
		}
		char aTime[64];
		FormatSecondsMs(DiffMs < 0 ? -(int64_t)DiffMs : (int64_t)DiffMs, aTime, sizeof(aTime));
		str_format(pBuffer, BufferSize, "%s%s", DiffMs < 0 ? "-" : "+", aTime);
	}

	void FormatDateTime(int64_t UnixTime, char *pBuffer, int BufferSize)
	{
		if(pBuffer == nullptr || BufferSize <= 0)
			return;
		if(UnixTime <= 0)
		{
			pBuffer[0] = '\0';
			return;
		}
		str_timestamp_ex((time_t)UnixTime, pBuffer, BufferSize, "%Y-%m-%d %H:%M:%S");
	}
} // namespace SaguasMapStats

using namespace SaguasMapStats;

namespace
{
	ColorRGBA ResultColor(int Result)
	{
		switch(Result)
		{
		case RESULT_FIRST:
		case RESULT_RECORD: return MenuStyle::Success;
		case RESULT_EQUAL: return MenuStyle::Link;
		default: return MenuStyle::Warning;
		}
	}

	ColorRGBA WithAlpha(ColorRGBA Color, float Alpha)
	{
		Color.a *= Alpha;
		return Color;
	}

	bool EventIsPress(const IInput::CEvent &Event, int Key)
	{
		return (Event.m_Flags & IInput::FLAG_PRESS) != 0 && Event.m_Key == Key;
	}

	CTeeRenderInfo MakeTeeRenderInfo(CGameClient *pClient, const char *pSkinName, int UseCustomColor, int ColorBody, int ColorFeet, float Size)
	{
		CTeeRenderInfo Info;
		Info.Apply(pClient->m_Skins.Find(pSkinName != nullptr && pSkinName[0] != '\0' ? pSkinName : "default"));
		Info.ApplyColors(UseCustomColor != 0, ColorBody, ColorFeet);
		Info.m_Size = Size;
		return Info;
	}
} // namespace

CSaguasMapStats::~CSaguasMapStats()
{
	m_Online.Abort();
	m_Db.Close();
}

bool CSaguasMapStats::IsEnabled() const
{
	return g_Config.m_SgMapStats != 0;
}

void CSaguasMapStats::OnInit()
{
	m_Enabled = IsEnabled();
	if(m_Enabled)
		EnsureDbOpen();
}

bool CSaguasMapStats::EnsureDbOpen()
{
	if(m_Db.IsOpen())
		return true;
	if(m_DbOpenAttempted && !m_Db.IsOpen())
		return false;
	m_DbOpenAttempted = true;
	if(m_Db.Open(Storage()))
		return true;
	log_error("saguas-mapstats", "database unavailable: %s", m_Db.Error());
	return false;
}

void CSaguasMapStats::OnShutdown()
{
	FlushSession();
	CloseSessionRuntime();
	m_Online.Abort();
	m_Db.Close();
}

int CSaguasMapStats::LocalClientId() const
{
	CGameClient *pClient = GameClient();
	if(pClient == nullptr)
		return -1;
	int Id = pClient->m_Snap.m_LocalClientId;
	if(Id >= 0 && Id < MAX_CLIENTS)
		return Id;
	const int Dummy = g_Config.m_ClDummy;
	if(Dummy >= 0 && Dummy < NUM_DUMMIES)
	{
		Id = pClient->m_aLocalIds[Dummy];
		if(Id >= 0 && Id < MAX_CLIENTS)
			return Id;
	}
	Id = pClient->m_aLocalIds[0];
	if(Id >= 0 && Id < MAX_CLIENTS)
		return Id;
	return -1;
}

const char *CSaguasMapStats::PlayerNameForUi() const
{
	CGameClient *pClient = GameClient();
	if(pClient != nullptr && Client()->State() == IClient::STATE_ONLINE)
	{
		const int LocalId = LocalClientId();
		if(LocalId >= 0 && LocalId < MAX_CLIENTS && pClient->m_aClients[LocalId].m_aName[0] != '\0')
			return pClient->m_aClients[LocalId].m_aName;
	}
	if(g_Config.m_PlayerName[0] != '\0')
		return g_Config.m_PlayerName;
	const char *pName = Client() != nullptr ? Client()->PlayerName() : nullptr;
	return pName != nullptr ? pName : "";
}

void CSaguasMapStats::SetEnabled(bool Enabled)
{
	if(m_Enabled == Enabled)
		return;
	m_Enabled = Enabled;
	if(!Enabled)
	{
		FlushSession();
		CloseSessionRuntime();
		DismissPopup();
		m_DbOpenAttempted = false;
	}
	else
	{
		m_DbOpenAttempted = false;
		EnsureDbOpen();
	}
}

void CSaguasMapStats::OnMapLoad()
{
	FlushSession();
	CloseSessionRuntime();
	DismissPopup();
	m_DbOpenAttempted = false;

	m_HasMap = false;
	m_aMapName[0] = '\0';
	m_aMapSha256[0] = '\0';
	if(GameClient()->Map() != nullptr)
	{
		str_copy(m_aMapName, GameClient()->Map()->BaseName(), sizeof(m_aMapName));
		sha256_str(GameClient()->Map()->Sha256(), m_aMapSha256, sizeof(m_aMapSha256));
		m_HasMap = m_aMapName[0] != '\0';
	}
	m_KeepMapOnReset = true;
}

void CSaguasMapStats::OnReset()
{
	DismissPopup();
	if(m_KeepMapOnReset)
	{
		m_KeepMapOnReset = false;
		// OnConnected calls OnMapLoad then OnReset. Keep the map identity
		// captured by OnMapLoad and wait for the first gameplay snapshot.
		CloseSessionRuntime();
		return;
	}
	FlushSession();
	CloseSessionRuntime();
	m_HasMap = false;
	m_aMapName[0] = '\0';
	m_aMapSha256[0] = '\0';
}

void CSaguasMapStats::CloseSessionRuntime()
{
	m_SessionInitialized = false;
	m_MapId = -1;
	m_PlayerId = -1;
	m_aPlayerName[0] = '\0';
	m_Stats = SMapStatsData{};
	m_Attempts = 0;
	m_CurrentAttempt = 0;
	m_WasRaceRunning = false;
	m_WasFrozen = false;
	m_SnapshotBaselineDone = false;
	m_PendingFreezes = 0;
	m_PendingDeaths = 0;
	m_PendingSaves = 0;
	m_PendingTimesSaved = 0;
	m_RunFreezes = 0;
	m_RunDeaths = 0;
	m_RunSaves = 0;
	m_RunTimesSaved = 0;
	m_LastPlaytimeMark = 0;
	m_HasDdrTimeFallback = false;
	m_LastFinishTimeMs = -1;
	m_LastFinishStamp = 0;
}

int64_t CSaguasMapStats::ConsumePlaytimeDelta()
{
	const int64_t Now = time_get();
	const int64_t Freq = time_freq();
	int64_t Seconds = 0;
	if(m_LastPlaytimeMark > 0 && Freq > 0 && Now > m_LastPlaytimeMark)
		Seconds = (Now - m_LastPlaytimeMark) / Freq;
	m_LastPlaytimeMark = Now;
	if(Seconds < 0)
		Seconds = 0;
	if(Seconds > 24 * 3600)
		Seconds = 24 * 3600;
	return Seconds;
}

void CSaguasMapStats::FlushSession()
{
	if(!m_SessionInitialized)
		return;
	const int64_t Playtime = ConsumePlaytimeDelta();
	if(m_Db.IsOpen())
	{
		SMapStatsDelta Delta;
		Delta.m_Freezes = m_PendingFreezes;
		Delta.m_Deaths = m_PendingDeaths;
		Delta.m_Saves = m_PendingSaves;
		Delta.m_TimesSaved = m_PendingTimesSaved;
		Delta.m_Attempts = m_Attempts;
		Delta.m_PlaytimeSeconds = Playtime;
		if(Delta.m_Freezes != 0 || Delta.m_Deaths != 0 || Delta.m_Saves != 0 || Delta.m_TimesSaved != 0 || Delta.m_Attempts > 0 || Delta.m_PlaytimeSeconds != 0)
			m_Db.FlushStats(m_MapId, m_PlayerId, Delta);
	}
	m_PendingFreezes = 0;
	m_PendingDeaths = 0;
	m_PendingSaves = 0;
	m_PendingTimesSaved = 0;
	m_CurrentAttempt = 0;
	m_LastPlaytimeMark = time_get();
}

bool CSaguasMapStats::SessionEnsureInitialized()
{
	if(!IsEnabled() || !m_HasMap || m_SessionInitialized)
		return m_SessionInitialized;
	if(!EnsureDbOpen())
		return false;

	const int LocalId = LocalClientId();
	if(LocalId < 0 || LocalId >= MAX_CLIENTS)
		return false;
	CGameClient *pClient = GameClient();
	CGameClient::CClientData &ClientData = pClient->m_aClients[LocalId];
	if(!ClientData.m_Active || ClientData.m_Team == TEAM_SPECTATORS)
		return false;

	char aName[64];
	if(ClientData.m_aName[0] != '\0')
		str_copy(aName, ClientData.m_aName, sizeof(aName));
	else if(g_Config.m_PlayerName[0] != '\0')
		str_copy(aName, g_Config.m_PlayerName, sizeof(aName));
	else if(Client()->PlayerName() != nullptr)
		str_copy(aName, Client()->PlayerName(), sizeof(aName));
	else
		str_copy(aName, "nameless tee", sizeof(aName));
	if(aName[0] == '\0')
		return false;

	if(!m_Db.EnsureMapStats(m_aMapName, m_aMapSha256, aName, &m_MapId, &m_PlayerId, &m_Stats))
		return false;

	m_SessionInitialized = true;
	str_copy(m_aPlayerName, aName, sizeof(m_aPlayerName));
	m_Attempts = m_Stats.m_Attempts;
	m_CurrentAttempt = 0;
	m_WasRaceRunning = false;
	m_WasFrozen = false;
	m_SnapshotBaselineDone = false;
	m_PendingFreezes = 0;
	m_PendingDeaths = 0;
	m_PendingSaves = 0;
	m_PendingTimesSaved = 0;
	m_RunFreezes = 0;
	m_RunDeaths = 0;
	m_RunSaves = 0;
	m_RunTimesSaved = 0;
	m_LastPlaytimeMark = time_get();
	m_HasDdrTimeFallback = false;
	m_LastFinishTimeMs = -1;
	m_LastFinishStamp = 0;
	return true;
}

void CSaguasMapStats::OnNewSnapshot()
{
	if(!IsEnabled() || Client()->State() != IClient::STATE_ONLINE || GameClient()->m_SuppressEvents)
		return;
	if(!m_SessionInitialized && !SessionEnsureInitialized())
		return;

	const int LocalId = LocalClientId();
	if(LocalId < 0 || LocalId >= MAX_CLIENTS)
		return;

	CGameClient *pClient = GameClient();
	const bool LocalAlive = pClient->m_Snap.m_pLocalCharacter != nullptr && !pClient->m_Snap.m_SpecInfo.m_Active;

	bool FrozenNow = false;
	if(LocalAlive)
	{
		CGameClient::CClientData &ClientData = pClient->m_aClients[LocalId];
		FrozenNow = ClientData.m_DeepFrozen || ClientData.m_LiveFrozen || ClientData.m_FreezeEnd != 0;
	}

	const CNetObj_GameInfo *pGameInfo = pClient->m_Snap.m_pGameInfoObj;
	const bool RaceNow = LocalAlive && pGameInfo != nullptr &&
			     (pGameInfo->m_GameStateFlags & GAMESTATEFLAG_RACETIME) != 0 &&
			     pClient->m_GameInfo.m_Race;

	if(!m_SnapshotBaselineDone)
	{
		m_WasFrozen = FrozenNow;
		m_WasRaceRunning = RaceNow;
		m_SnapshotBaselineDone = true;
		return;
	}

	if(FrozenNow && !m_WasFrozen)
	{
		m_PendingFreezes++;
		m_RunFreezes++;
	}
	m_WasFrozen = FrozenNow;

	if(RaceNow && !m_WasRaceRunning)
	{
		// Server race timer started: a new attempt began. This is a real
		// server state transition, so reconnect/snapshot refreshes do not
		// create attempts.
		m_Attempts++;
		m_CurrentAttempt = m_Attempts;
		m_RunFreezes = 0;
		m_RunDeaths = 0;
		m_RunSaves = 0;
		m_RunTimesSaved = 0;
		// A new race start separates finish messages of different attempts.
		m_LastFinishTimeMs = -1;
		m_LastFinishStamp = 0;
	}
	m_WasRaceRunning = RaceNow;
}

void CSaguasMapStats::ProcessKill(int Victim, int LocalId)
{
	if(!m_SessionInitialized || LocalId < 0 || Victim != LocalId)
		return;
	m_PendingDeaths++;
	m_RunDeaths++;
}

void CSaguasMapStats::OnMessage(int MsgType, void *pRawMsg)
{
	if(!IsEnabled() || Client()->State() != IClient::STATE_ONLINE || GameClient()->m_SuppressEvents)
		return;

	const int LocalId = LocalClientId();

	if(MsgType == NETMSGTYPE_SV_RACEFINISH)
	{
		const CNetMsg_Sv_RaceFinish *pMsg = (const CNetMsg_Sv_RaceFinish *)pRawMsg;
		if(LocalId < 0 || pMsg->m_ClientId != LocalId || !m_SessionInitialized)
			return;
		// Authoritative finish time in milliseconds from the server.
		m_HasDdrTimeFallback = false;
		CommitFinish(pMsg->m_Time);
	}
	else if(MsgType == NETMSGTYPE_SV_DDRACETIME || MsgType == NETMSGTYPE_SV_DDRACETIMELEGACY)
	{
		const CNetMsg_Sv_DDRaceTime *pMsg = (const CNetMsg_Sv_DDRaceTime *)pRawMsg;
		if(pMsg->m_Finish == 0 || !m_SessionInitialized)
			return;
		// Legacy fallback only. DDNet servers also send SV_RACEFINISH with
		// millisecond precision right after this message, which cancels it.
		m_HasDdrTimeFallback = true;
		m_DdrTimeCs = pMsg->m_Time;
		m_DdrTimeTick = Client()->GameTick(g_Config.m_ClDummy);
	}
	else if(MsgType == NETMSGTYPE_SV_KILLMSG)
	{
		const CNetMsg_Sv_KillMsg *pMsg = (const CNetMsg_Sv_KillMsg *)pRawMsg;
		ProcessKill(pMsg->m_Victim, LocalId);
	}
}

void CSaguasMapStats::CommitFinish(int TimeMs)
{
	if(!IsEnabled() || !m_SessionInitialized || !m_Db.IsOpen())
		return;
	if(TimeMs <= 0)
		return;

	// A single conclusion must produce a single record and popup. A duplicate
	// finish message arriving immediately after the first one is ignored.
	const int64_t Now = time_get();
	const int64_t Freq = time_freq();
	if(m_LastFinishTimeMs == TimeMs && m_LastFinishStamp > 0 && Freq > 0 && Now - m_LastFinishStamp < Freq / 2)
		return;

	const int LocalId = LocalClientId();
	if(LocalId < 0 || LocalId >= MAX_CLIENTS)
		return;
	CGameClient *pClient = GameClient();
	CGameClient::CClientData &ClientData = pClient->m_aClients[LocalId];

	if(m_CurrentAttempt <= 0)
	{
		m_Attempts++;
		m_CurrentAttempt = m_Attempts > 0 ? m_Attempts : 1;
	}
	const int Attempt = m_CurrentAttempt;

	SMapStatsFinishInput Input;
	Input.m_MapId = m_MapId;
	Input.m_PlayerId = m_PlayerId;
	Input.m_TimeMs = TimeMs;
	Input.m_Attempt = Attempt;
	Input.m_PendingFreezes = m_PendingFreezes;
	Input.m_PendingDeaths = m_PendingDeaths;
	Input.m_PendingSaves = m_PendingSaves;
	Input.m_PendingTimesSaved = m_PendingTimesSaved;
	Input.m_RunFreezes = m_RunFreezes;
	Input.m_RunDeaths = m_RunDeaths;
	Input.m_RunSaves = m_RunSaves;
	Input.m_RunTimesSaved = m_RunTimesSaved;
	Input.m_PendingPlaytimeSeconds = ConsumePlaytimeDelta();
	if(ClientData.m_aSkinName[0] != '\0')
	{
		str_copy(Input.m_aSkin, ClientData.m_aSkinName, sizeof(Input.m_aSkin));
		Input.m_SkinUseCustomColor = ClientData.m_UseCustomColor;
		Input.m_SkinColorBody = ClientData.m_ColorBody;
		Input.m_SkinColorFeet = ClientData.m_ColorFeet;
	}
	else
	{
		str_copy(Input.m_aSkin, g_Config.m_ClPlayerSkin, sizeof(Input.m_aSkin));
		Input.m_SkinUseCustomColor = g_Config.m_ClPlayerUseCustomColor;
		Input.m_SkinColorBody = g_Config.m_ClPlayerColorBody;
		Input.m_SkinColorFeet = g_Config.m_ClPlayerColorFeet;
	}
	if(Input.m_aSkin[0] == '\0')
		str_copy(Input.m_aSkin, "default", sizeof(Input.m_aSkin));
	Input.m_FinishedAt = (int64_t)std::time(nullptr);
	str_copy(Input.m_aServer, Client()->ServerInfo().m_aAddress, sizeof(Input.m_aServer));
	str_copy(Input.m_aMapSha256, m_aMapSha256, sizeof(Input.m_aMapSha256));

	SMapStatsFinishResult Result;
	if(!m_Db.RecordFinish(Input, &Result))
	{
		log_error("saguas-mapstats", "failed to record finish: %s", m_Db.Error());
		return;
	}

	m_LastFinishTimeMs = TimeMs;
	m_LastFinishStamp = time_get();
	m_PendingFreezes = 0;
	m_PendingDeaths = 0;
	m_PendingSaves = 0;
	m_PendingTimesSaved = 0;
	m_RunFreezes = 0;
	m_RunDeaths = 0;
	m_RunSaves = 0;
	m_RunTimesSaved = 0;
	m_CurrentAttempt = 0;
	m_Attempts = Result.m_Attempts;
	m_LastPlaytimeMark = time_get();

	ShowPopup(Result, Input);
}

void CSaguasMapStats::ShowPopup(const SMapStatsFinishResult &Result, const SMapStatsFinishInput &Input)
{
	m_PopupActive = true;
	m_PopupStartTime = time_get();
	m_PopupResult = Result.m_Result;
	m_PopupTimeMs = Input.m_TimeMs;
	m_PopupHasPreviousBest = Result.m_HasPreviousBest;
	m_PopupPreviousBestMs = Result.m_PreviousBestMs;
	m_PopupDiffMs = Result.m_DiffMs;
	m_PopupNewBestMs = Result.m_NewBestMs;
	m_PopupAttempt = Input.m_Attempt;
	m_PopupFreezes = Input.m_RunFreezes;
	m_PopupDeaths = Input.m_RunDeaths;
	m_PopupSaves = Input.m_RunSaves;
	str_copy(m_aPopupMap, m_aMapName, sizeof(m_aPopupMap));
	str_copy(m_aPopupPlayer, m_aPlayerName, sizeof(m_aPopupPlayer));
	str_copy(m_aPopupSkin, Input.m_aSkin, sizeof(m_aPopupSkin));
	m_PopupSkinUseCustomColor = Input.m_SkinUseCustomColor;
	m_PopupSkinColorBody = Input.m_SkinColorBody;
	m_PopupSkinColorFeet = Input.m_SkinColorFeet;
}

void CSaguasMapStats::DismissPopup()
{
	m_PopupActive = false;
}

void CSaguasMapStats::OnUpdate()
{
	// Online lookups are strictly user-triggered and only polled while a
	// request is pending. Idle calls are cheap and local stats never depend on it.
	m_Online.OnUpdate();
	SMapStatsOnlineCache NewOnline;
	if(m_Online.ConsumeResult(&NewOnline))
	{
		if(m_Db.IsOpen())
			m_Db.SaveOnlineProfile(NewOnline);
	}

	const bool NowEnabled = IsEnabled();
	if(NowEnabled != m_Enabled)
		SetEnabled(NowEnabled);
	if(!m_Enabled)
		return;

	if(m_HasDdrTimeFallback)
	{
		const int TickNow = Client()->GameTick(g_Config.m_ClDummy);
		if(TickNow - m_DdrTimeTick > 3)
		{
			m_HasDdrTimeFallback = false;
			if(Client()->State() == IClient::STATE_ONLINE)
				CommitFinish(m_DdrTimeCs * 10);
		}
	}

	if(m_PopupActive && m_PopupStartTime > 0)
	{
		const int64_t Freq = time_freq();
		if(Freq > 0 && (double)(time_get() - m_PopupStartTime) / (double)Freq > 10.0)
			DismissPopup();
	}
}

bool CSaguasMapStats::OnInput(const IInput::CEvent &Event)
{
	if(!m_Enabled || !m_PopupActive || Client()->State() != IClient::STATE_ONLINE)
		return false;
	if(GameClient()->m_SaguasFocus.HideSecondaryUi())
		return false;
	if(GameClient()->m_Menus.IsActive())
		return false;
	if(EventIsPress(Event, KEY_ESCAPE) || EventIsPress(Event, KEY_RETURN))
	{
		DismissPopup();
		return true;
	}
	return false;
}

void CSaguasMapStats::OnRender()
{
	if(!m_Enabled || !m_PopupActive || Client()->State() != IClient::STATE_ONLINE)
		return;
	if(GameClient()->m_SaguasFocus.HideSecondaryUi())
		return;
	RenderPopup();
}

void CSaguasMapStats::RenderPopup()
{
	const int64_t Freq = time_freq();
	const double Elapsed = Freq > 0 ? (double)(time_get() - m_PopupStartTime) / (double)Freq : 0.0;
	if(Elapsed > 10.0)
	{
		DismissPopup();
		return;
	}
	const float FadeIn = std::clamp((float)(Elapsed / 0.32), 0.0f, 1.0f);
	const float FadeOut = std::clamp((float)((10.0 - Elapsed) / 1.2), 0.0f, 1.0f);
	const float Alpha = std::min(FadeIn, FadeOut);
	const float Eased = 1.0f - (1.0f - FadeIn) * (1.0f - FadeIn) * (1.0f - FadeIn);

	const float ScreenH = 600.0f;
	const float ScreenW = 600.0f * Graphics()->ScreenAspect();
	Graphics()->MapScreenToSize(ScreenW, ScreenH);

	const float PanelW = std::min(ScreenW - 40.0f, 640.0f);
	const float PanelH = 246.0f;
	const float PanelX = (ScreenW - PanelW) * 0.5f;
	const float PanelY = 70.0f - (1.0f - Eased) * 16.0f;
	const ColorRGBA Accent = ResultColor(m_PopupResult);

	float Pulse = 1.0f;
	if(m_PopupResult == RESULT_RECORD || m_PopupResult == RESULT_FIRST)
		Pulse = 1.0f + 0.035f * sinf((float)Elapsed * 7.0f) * expf(-(float)Elapsed * 1.8f);

	CUIRect BorderRect{PanelX, PanelY, PanelW, PanelH};
	BorderRect.Draw(WithAlpha(Accent, Alpha * 0.85f), IGraphics::CORNER_ALL, 10.0f);
	CUIRect Panel = BorderRect;
	Panel.Margin(1.5f, &Panel);
	Panel.Draw(WithAlpha(MenuStyle::Panel, Alpha), IGraphics::CORNER_ALL, 8.5f);

	// Animated accent line at the top of the card.
	{
		const float LineW = (PanelW - 48.0f) * (0.35f + 0.65f * Eased) * std::clamp(Pulse, 0.96f, 1.04f);
		CUIRect Line{Panel.x + (Panel.w - LineW) * 0.5f, Panel.y + 6.0f, LineW, 3.0f};
		Line.Draw(WithAlpha(Accent, Alpha), IGraphics::CORNER_ALL, 1.5f);
	}

	CUIRect Inner = Panel;
	Inner.Margin(16.0f, &Inner);

	// Skin card with the real tee render used at completion.
	CUIRect SkinCard;
	Inner.VSplitLeft(78.0f, &SkinCard, &Inner);
	CUIRect TeeBox = SkinCard;
	TeeBox.h = 82.0f;
	TeeBox.Draw(WithAlpha(MenuStyle::Surface, Alpha), IGraphics::CORNER_ALL, 6.0f);
	const CTeeRenderInfo TeeInfo = MakeTeeRenderInfo(GameClient(), m_aPopupSkin, m_PopupSkinUseCustomColor, m_PopupSkinColorBody, m_PopupSkinColorFeet, 46.0f);
	RenderTools()->RenderIdleTeeAtCenter(&TeeInfo, vec2(TeeBox.x + TeeBox.w * 0.5f, TeeBox.y + TeeBox.h * 0.5f + 3.0f), EMOTE_NORMAL);
	{
		char aSkinLabel[32];
		str_utf8_truncate(aSkinLabel, sizeof(aSkinLabel), m_aPopupSkin[0] != '\0' ? m_aPopupSkin : "default", 12);
		TextRender()->TextColor(WithAlpha(MenuStyle::TextMuted, Alpha));
		const float W = TextRender()->TextWidth(8.0f, aSkinLabel);
		TextRender()->Text(SkinCard.x + (SkinCard.w - W) * 0.5f, TeeBox.y + TeeBox.h + 8.0f, 8.0f, aSkinLabel);
	}
	Inner.VSplitLeft(8.0f, nullptr, &Inner);

	auto DrawCentered = [&](float X, float Y, float W, float Size, ColorRGBA Color, const char *pText) {
		const float TextW = TextRender()->TextWidth(Size, pText);
		TextRender()->TextColor(Color);
		TextRender()->Text(X + (W - TextW) * 0.5f, Y, Size, pText);
	};

	// Map and player header.
	{
		char aMapBuf[128];
		str_utf8_truncate(aMapBuf, sizeof(aMapBuf), m_aPopupMap, 34);
		TextRender()->TextColor(WithAlpha(MenuStyle::TextSecondary, Alpha));
		TextRender()->Text(Inner.x, Inner.y, 11.0f, aMapBuf);
		char aPlayerBuf[64];
		str_utf8_truncate(aPlayerBuf, sizeof(aPlayerBuf), m_aPopupPlayer, 20);
		const float PlayerW = TextRender()->TextWidth(10.0f, aPlayerBuf);
		TextRender()->TextColor(WithAlpha(MenuStyle::TextMuted, Alpha));
		TextRender()->Text(Inner.x + Inner.w - PlayerW, Inner.y + 1.0f, 10.0f, aPlayerBuf);
	}

	// Result message, sized to fit the card.
	{
		const char *pMessage = ResultMessage(m_PopupResult);
		float FontSize = 16.0f;
		while(FontSize > 10.5f && TextRender()->TextWidth(FontSize, pMessage) > Inner.w - 4.0f)
			FontSize -= 0.5f;
		DrawCentered(Inner.x, Inner.y + 22.0f, Inner.w, FontSize, WithAlpha(Accent, Alpha), pMessage);
	}

	// Final time.
	{
		char aTime[64];
		FormatTimeMs(m_PopupTimeMs, aTime, sizeof(aTime));
		const float FontSize = 31.0f * std::clamp(Pulse, 0.98f, 1.04f);
		DrawCentered(Inner.x, Inner.y + 46.0f, Inner.w, FontSize, ColorRGBA(1.0f, 1.0f, 1.0f, Alpha), aTime);
	}

	// Comparison lines.
	{
		char aPrev[64];
		char aNewBest[64];
		char aLine[192];
		char aSeconds[64];
		if(m_PopupResult == RESULT_RECORD)
		{
			FormatTimeMs(m_PopupPreviousBestMs, aPrev, sizeof(aPrev));
			str_format(aLine, sizeof(aLine), "Recorde anterior: %s", aPrev);
			DrawCentered(Inner.x, Inner.y + 88.0f, Inner.w, 10.5f, WithAlpha(MenuStyle::TextSecondary, Alpha), aLine);
			FormatTimeMs(m_PopupNewBestMs, aNewBest, sizeof(aNewBest));
			FormatSecondsMs(-(int64_t)m_PopupDiffMs, aSeconds, sizeof(aSeconds));
			str_format(aLine, sizeof(aLine), "Novo recorde: %s   |   Economizou: %s", aNewBest, aSeconds);
			DrawCentered(Inner.x, Inner.y + 104.0f, Inner.w, 11.5f, WithAlpha(Accent, Alpha), aLine);
		}
		else if(m_PopupResult == RESULT_FIRST)
		{
			DrawCentered(Inner.x, Inner.y + 88.0f, Inner.w, 10.5f, WithAlpha(MenuStyle::TextSecondary, Alpha), "Primeira conclusão registrada neste mapa");
			FormatTimeMs(m_PopupNewBestMs, aPrev, sizeof(aPrev));
			str_format(aLine, sizeof(aLine), "Novo recorde: %s", aPrev);
			DrawCentered(Inner.x, Inner.y + 104.0f, Inner.w, 11.5f, WithAlpha(Accent, Alpha), aLine);
		}
		else if(m_PopupResult == RESULT_EQUAL)
		{
			FormatTimeMs(m_PopupNewBestMs, aPrev, sizeof(aPrev));
			str_format(aLine, sizeof(aLine), "Recorde pessoal: %s", aPrev);
			DrawCentered(Inner.x, Inner.y + 88.0f, Inner.w, 10.5f, WithAlpha(MenuStyle::TextSecondary, Alpha), aLine);
			DrawCentered(Inner.x, Inner.y + 104.0f, Inner.w, 11.5f, WithAlpha(Accent, Alpha), "Você repetiu seu melhor tempo");
		}
		else
		{
			FormatTimeMs(m_PopupNewBestMs, aPrev, sizeof(aPrev));
			str_format(aLine, sizeof(aLine), "Melhor tempo: %s (mantido)", aPrev);
			DrawCentered(Inner.x, Inner.y + 88.0f, Inner.w, 10.5f, WithAlpha(MenuStyle::TextSecondary, Alpha), aLine);
			FormatSecondsMs((int64_t)m_PopupDiffMs, aSeconds, sizeof(aSeconds));
			str_format(aLine, sizeof(aLine), "Mais lento por: +%s", aSeconds);
			DrawCentered(Inner.x, Inner.y + 104.0f, Inner.w, 11.5f, WithAlpha(Accent, Alpha), aLine);
		}
	}

	// Event summary row.
	{
		char aStatsLine[256];
		str_format(aStatsLine, sizeof(aStatsLine), "Tentativa %d   |   Congelamentos %d   |   Mortes %d   |   Salvamentos n/a",
			m_PopupAttempt, m_PopupFreezes, m_PopupDeaths);
		DrawCentered(Panel.x + 16.0f, Panel.y + Panel.h - 36.0f, Panel.w - 32.0f, 10.0f, WithAlpha(MenuStyle::TextSecondary, Alpha), aStatsLine);
		DrawCentered(Panel.x + 16.0f, Panel.y + Panel.h - 19.0f, Panel.w - 32.0f, 8.0f, WithAlpha(MenuStyle::TextMuted, Alpha), "Pressione Esc ou Enter para fechar");
	}

	TextRender()->TextColor(TextRender()->DefaultTextColor());
}

void CSaguasMapStats::RefreshSummaries()
{
	m_vSummaries.clear();
	// Opening the database for reading is allowed while recording is
	// disabled, so existing history remains browsable with the toggle off.
	if(!m_Db.IsOpen() && !EnsureDbOpen())
		return;
	const char *pName = PlayerNameForUi();
	if(pName == nullptr || pName[0] == '\0')
		return;
	m_Db.LoadSummaries(pName, &m_vSummaries);
}

bool CSaguasMapStats::LoadRuns(int MapId)
{
	m_vRuns.clear();
	m_RunsMapId = MapId;
	if(!m_Db.IsOpen() && !EnsureDbOpen())
		return false;
	int PlayerId = -1;
	for(const SMapStatsSummary &Summary : m_vSummaries)
	{
		if(Summary.m_MapId == MapId)
		{
			PlayerId = Summary.m_PlayerId;
			break;
		}
	}
	if(PlayerId < 0)
		return false;
	return m_Db.LoadRuns(MapId, PlayerId, &m_vRuns);
}

void CSaguasMapStats::LookupOfficial(const char *pPlayer, bool Force)
{
	if(pPlayer == nullptr || pPlayer[0] == '\0')
	{
		m_Online.Fetch(pPlayer, GameClient()->Http());
		return;
	}
	char aName[64];
	str_copy(aName, pPlayer, sizeof(aName));
	char *pStart = aName;
	while(*pStart != '\0' && *pStart == ' ')
		pStart++;
	if(pStart != aName)
		memmove(aName, pStart, strlen(pStart) + 1);
	size_t Len = strlen(aName);
	while(Len > 0 && aName[Len - 1] == ' ')
		aName[--Len] = '\0';
	if(aName[0] == '\0')
	{
		m_Online.Fetch(nullptr, GameClient()->Http());
		return;
	}

	if(!Force && m_Db.IsOpen())
	{
		SMapStatsOnlineCache Cached;
		if(m_Db.LoadOnlineProfile(aName, &Cached) && Cached.m_FetchedAt > 0)
		{
			const int64_t Now = (int64_t)std::time(nullptr);
			if(Now >= Cached.m_FetchedAt && Now - Cached.m_FetchedAt < 15 * 60)
			{
				m_Online.SetCached(Cached);
				return;
			}
		}
	}
	m_Online.Fetch(aName, GameClient()->Http());
}

void CSaguasMapStats::ResetOfficial()
{
	m_Online.Reset();
}
