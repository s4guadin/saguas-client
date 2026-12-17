/* Saguas background alerts: unfreeze and move/tile change detection while the
 * game window is in the background, with independent sound, taskbar flash and
 * desktop notification methods. */

#include "saguas_alerts.h"

#include <base/math.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/kernel.h>
#include <engine/notifications.h>
#include <engine/shared/config.h>
#include <engine/sound.h>

#include <generated/protocol.h>

#include <game/client/components/sounds.h>
#include <game/client/gameclient.h>
#include <game/collision.h>
#include <game/localization.h>

#include <algorithm>

#if defined(CONF_FAMILY_WINDOWS)
#include <windows.h>
#endif

void CSaguasAlerts::ResetBaseline()
{
	m_Initialized = false;
	m_WasActive = false;
	m_WasSpectating = false;
	m_LastLocalId = -1;
	m_LastDummy = -1;
	m_LastTile = -1;
	m_LastFrozen = false;
	m_LastPos = vec2(0.0f, 0.0f);
	m_LastRoundStartTick = -1;
	m_LastGameTick = -1;
}

void CSaguasAlerts::ResetAll()
{
	ResetBaseline();
	m_LastMapCrc = 0;
	m_LastMapSize = -1;
	m_SnapshotCountSinceReset = 0;
	m_GraceUntil = 0;
	m_LastUnfreezeAlertTime = 0;
	m_LastTileAlertTime = 0;
}

void CSaguasAlerts::OnStateChange(int NewState, int OldState)
{
	ResetAll();
	if(NewState == IClient::STATE_ONLINE)
		m_GraceUntil = time_get() + time_freq() / 2;
}

void CSaguasAlerts::FireAlert(const char *pMessage)
{
	if(g_Config.m_SgAlertSound)
	{
		ISound *pSound = Sound();
		const bool AudioReady = pSound && pSound->IsSoundEnabled() && g_Config.m_SndEnable &&
					g_Config.m_SndVolume > 0 && g_Config.m_SndChatVolume > 0 &&
					!g_Config.m_SndNonactiveMute;
		if(AudioReady)
		{
			GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_CHAT_HIGHLIGHT, 1.0f);
		}
#if defined(CONF_FAMILY_WINDOWS)
		else
		{
			MessageBeep(MB_ICONASTERISK);
		}
#endif
	}

	if(g_Config.m_SgAlertFlash)
	{
		if(IEngineGraphics *pGraphics = Kernel()->RequestInterface<IEngineGraphics>())
			pGraphics->NotifyWindow();
	}

	if(g_Config.m_SgAlertDesktop)
	{
		if(INotifications *pNotifications = Kernel()->RequestInterface<INotifications>())
			pNotifications->Notify("SAGUAS", pMessage);
	}
}

void CSaguasAlerts::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE)
	{
		ResetBaseline();
		return;
	}

	const bool AlertUnfreeze = g_Config.m_SgAlertUnfreeze != 0;
	const bool AlertMoved = g_Config.m_SgAlertMoved != 0;
	if(!AlertUnfreeze && !AlertMoved)
	{
		ResetBaseline();
		return;
	}

	IEngineGraphics *pGraphics = Kernel()->RequestInterface<IEngineGraphics>();
	if(pGraphics == nullptr || !GameClient()->Map()->IsLoaded() || Collision()->GetWidth() <= 0 || Collision()->GetHeight() <= 0)
	{
		ResetBaseline();
		return;
	}

	const unsigned CurMapCrc = GameClient()->Map()->Crc();
	const int CurMapSize = GameClient()->Map()->Size();
	const int64_t Now = time_get();
	if(CurMapCrc != m_LastMapCrc || CurMapSize != m_LastMapSize)
	{
		ResetBaseline();
		m_LastMapCrc = CurMapCrc;
		m_LastMapSize = CurMapSize;
		m_SnapshotCountSinceReset = 0;
		m_GraceUntil = Now + time_freq() / 2;
		return;
	}

	if(GameClient()->m_SuppressEvents || GameClient()->m_Snap.m_pGameInfoObj == nullptr || GameClient()->IsWorldPaused())
	{
		ResetBaseline();
		return;
	}

	const int CurDummy = std::clamp(g_Config.m_ClDummy, 0, NUM_DUMMIES - 1);
	if(GameClient()->IsDummySwapping() || (CurDummy != 0 && !Client()->DummyConnected()))
	{
		ResetBaseline();
		return;
	}

	const int CurRoundStartTick = GameClient()->m_Snap.m_pGameInfoObj->m_RoundStartTick;
	const int CurGameTick = Client()->GameTick(CurDummy);
	if(m_Initialized && (CurRoundStartTick != m_LastRoundStartTick || CurGameTick < m_LastGameTick))
	{
		ResetBaseline();
		m_SnapshotCountSinceReset = 0;
		m_GraceUntil = Now + time_freq() / 2;
		return;
	}

	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	if(!in_range(LocalId, 0, MAX_CLIENTS - 1))
	{
		ResetBaseline();
		return;
	}

	const auto &ClientData = GameClient()->m_aClients[LocalId];
	if(GameClient()->m_Snap.m_SpecInfo.m_Active || ClientData.m_Team == TEAM_SPECTATORS || ClientData.m_Paused || ClientData.m_Spec)
	{
		ResetBaseline();
		m_WasSpectating = true;
		return;
	}

	const auto &CharSnap = GameClient()->m_Snap.m_aCharacters[LocalId];
	if(!CharSnap.m_Active)
	{
		ResetBaseline();
		return;
	}

	const vec2 Pos = vec2((float)CharSnap.m_Cur.m_X, (float)CharSnap.m_Cur.m_Y);
	const int CurTile = Collision()->GetPureMapIndex(Pos);

	bool CurFrozen = false;
	if(CharSnap.m_HasExtendedData)
		CurFrozen = (CharSnap.m_ExtendedData.m_FreezeEnd != 0);
	else if(!GameClient()->m_GameInfo.m_EntitiesVanilla)
		CurFrozen = (CharSnap.m_Cur.m_Weapon == WEAPON_NINJA);

	if(ClientData.m_FreezeEnd != 0 || ClientData.m_DeepFrozen || ClientData.m_LiveFrozen)
		CurFrozen = true;

	const bool WindowActive = pGraphics->WindowActive() != 0;
	const bool ContextChanged = !m_Initialized || !m_WasActive || m_WasSpectating ||
				    LocalId != m_LastLocalId || CurDummy != m_LastDummy;

	if(WindowActive || ContextChanged || m_SnapshotCountSinceReset < 2 || Now < m_GraceUntil)
	{
		m_Initialized = true;
		m_WasActive = true;
		m_WasSpectating = false;
		m_LastLocalId = LocalId;
		m_LastDummy = CurDummy;
		m_LastRoundStartTick = CurRoundStartTick;
		m_LastGameTick = CurGameTick;
		m_LastTile = CurTile;
		m_LastFrozen = CurFrozen;
		m_LastPos = Pos;
		if(m_SnapshotCountSinceReset < 1000)
			m_SnapshotCountSinceReset++;
		return;
	}

	const bool AnyAlertMethodEnabled = g_Config.m_SgAlertSound || g_Config.m_SgAlertFlash || g_Config.m_SgAlertDesktop;
	const bool Unfroze = AlertUnfreeze && m_LastFrozen && !CurFrozen;
	const bool TileOrPosChanged = AlertMoved && (CurTile != m_LastTile || distance(Pos, m_LastPos) > 32.0f);
	const int64_t Cooldown = time_freq() * 2;

	if(AnyAlertMethodEnabled)
	{
		if(Unfroze && (m_LastUnfreezeAlertTime == 0 || (Now - m_LastUnfreezeAlertTime) >= Cooldown))
		{
			m_LastUnfreezeAlertTime = Now;
			if(TileOrPosChanged)
				m_LastTileAlertTime = Now;
			FireAlert(Localize("You were unfrozen!"));
		}
		else if(TileOrPosChanged && (m_LastTileAlertTime == 0 || (Now - m_LastTileAlertTime) >= Cooldown))
		{
			m_LastTileAlertTime = Now;
			FireAlert(Localize("You were moved or a block changed!"));
		}
	}

	m_LastFrozen = CurFrozen;
	m_LastRoundStartTick = CurRoundStartTick;
	m_LastGameTick = CurGameTick;
	if(CurTile != m_LastTile || distance(Pos, m_LastPos) > 32.0f)
	{
		m_LastTile = CurTile;
		m_LastPos = Pos;
	}

	if(m_SnapshotCountSinceReset < 1000)
		m_SnapshotCountSinceReset++;
}
