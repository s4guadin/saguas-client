#include "saguas_finish.h"

#include <base/log.h>
#include <base/time.h>

#include <engine/shared/config.h>

#include <game/client/gameclient.h>
#include <game/collision.h>
#include <game/localization.h>
#include <game/mapitems.h>

void CSaguasFinish::OnMapLoad()
{
	m_vFinishTiles.clear();
	Restore();

	const CCollision *pCollision = GameClient()->Collision();
	if(pCollision == nullptr || pCollision->GetWidth() <= 0)
		return;

	const int Size = pCollision->GetWidth() * pCollision->GetHeight();
	for(int Index = 0; Index < Size; Index++)
	{
		if(pCollision->GetTileIndex(Index) == TILE_FINISH || pCollision->GetFrontTileIndex(Index) == TILE_FINISH)
			m_vFinishTiles.push_back(pCollision->GetPos(Index));
	}
	log_info("saguas-finish", "%d finish tiles on this map", (int)m_vFinishTiles.size());
}

void CSaguasFinish::OnStateChange(int NewState, int OldState)
{
	if(NewState != IClient::STATE_ONLINE)
	{
		Restore();
		m_vFinishTiles.clear();
	}
}

void CSaguasFinish::Rename(const char *pName)
{
	str_copy(g_Config.m_PlayerName, pName);
	if(Client()->State() != IClient::STATE_ONLINE)
		return; // the name is back in the config, nothing to tell a server
	GameClient()->SendInfo(false);
	// Servers refuse a second change too soon after the first one.
	m_NextChange = time_get() + time_freq() * 6;
}

void CSaguasFinish::Restore()
{
	if(!m_Renamed)
		return;
	m_Renamed = false;
	if(m_aOldName[0] != '\0')
		Rename(m_aOldName);
	m_aOldName[0] = '\0';
}

void CSaguasFinish::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	if(g_Config.m_SgFinishName == 0 || g_Config.m_SgFinishNameText[0] == '\0')
	{
		Restore();
		return;
	}

	const int64_t Now = time_get();
	if(Now < m_NextCheck)
		return;
	m_NextCheck = Now + time_freq() / 4;

	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	if(m_vFinishTiles.empty() || LocalId < 0 || GameClient()->m_Snap.m_SpecInfo.m_Active ||
		GameClient()->m_Snap.m_pLocalCharacter == nullptr)
	{
		return;
	}

	const vec2 Pos = GameClient()->m_aClients[LocalId].m_RenderPos;
	const float Near = g_Config.m_SgFinishNameDistance * 32.0f;
	// A margin keeps the name from flipping back and forth on the edge.
	const float Far = Near + 6.0f * 32.0f;

	float Closest = 1e9f;
	for(const vec2 &Tile : m_vFinishTiles)
	{
		const float Dist = distance(Pos, Tile);
		if(Dist < Closest)
			Closest = Dist;
	}

	if(Now < m_NextChange)
		return;

	if(!m_Renamed && Closest <= Near)
	{
		str_copy(m_aOldName, g_Config.m_PlayerName);
		m_Renamed = true;
		Rename(g_Config.m_SgFinishNameText);
		char aBuf[128];
		str_format(aBuf, sizeof(aBuf), Localize("Near the finish: name changed to %s"), g_Config.m_SgFinishNameText);
		GameClient()->Echo(aBuf);
	}
	else if(m_Renamed && Closest > Far)
	{
		char aBuf[128];
		str_format(aBuf, sizeof(aBuf), Localize("Away from the finish: name back to %s"), m_aOldName);
		Restore();
		GameClient()->Echo(aBuf);
	}
}
