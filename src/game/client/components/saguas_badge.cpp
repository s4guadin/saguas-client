#include "saguas_badge.h"

#include <base/str.h>

#include <engine/shared/config.h>
#include <engine/shared/protocol.h>
#include <engine/storage.h>

#include <game/client/gameclient.h>

#include <cstring>

void CSaguasBadge::OnInit()
{
	g_Config.m_ClSaguasBadge = 1;
	g_Config.m_ClSaguasBadgeScoreboard = 1;
	g_Config.m_ClSaguasBadgeNameplate = 0;
	m_Texture = Graphics()->LoadTexture("saguas_badge.png", IStorage::TYPE_ALL);
}

void CSaguasBadge::OnUpdate()
{
	if(g_Config.m_ClSaguasBadge != 1)
		g_Config.m_ClSaguasBadge = 1;
	if(g_Config.m_ClSaguasBadgeScoreboard != 1)
		g_Config.m_ClSaguasBadgeScoreboard = 1;
	if(g_Config.m_ClSaguasBadgeNameplate != 0)
		g_Config.m_ClSaguasBadgeNameplate = 0;
}

void CSaguasBadge::OnShutdown()
{
	Graphics()->UnloadTexture(&m_Texture);
}

bool CSaguasBadge::IsClient(int ClientId) const
{
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return false;

	if(ClientId == GameClient()->m_aLocalIds[0] || ClientId == GameClient()->m_aLocalIds[1])
		return true;

	return GameClient()->m_aClients[ClientId].m_IsSaguasClient;
}

void CSaguasBadge::DecorateColors(int &ColorBody, int &ColorFeet)
{
	ColorBody = (ColorBody & 0xFFFFFF) | (COLOR_MARKER_BODY << 24);
	ColorFeet = (ColorFeet & 0xFFFFFF) | (COLOR_MARKER_FEET << 24);
}

bool CSaguasBadge::HasColorMarker(int ColorBody, int ColorFeet)
{
	return (static_cast<unsigned>(ColorBody) >> 24) == static_cast<unsigned>(COLOR_MARKER_BODY) &&
	       (static_cast<unsigned>(ColorFeet) >> 24) == static_cast<unsigned>(COLOR_MARKER_FEET);
}

void CSaguasBadge::AddClanMarker(const char *pClan, char *pBuffer, int BufferSize)
{
	str_copy(pBuffer, pClan, BufferSize);
	if(!g_Config.m_ClSaguasBadge)
		return;

	const int ClanLength = str_length(pBuffer);
	const int MarkerLength = str_length(CLAN_MARKER);
	// The server stores at most MAX_CLAN_LENGTH - 1 bytes of the clan.
	if(ClanLength + MarkerLength >= MAX_CLAN_LENGTH)
		return;
	if(ClanLength + MarkerLength >= BufferSize)
		return;

	str_append(pBuffer, CLAN_MARKER, BufferSize);
}

bool CSaguasBadge::StripClanMarker(char *pClan)
{
	bool Found = false;
	const int MarkerLength = str_length(CLAN_MARKER);
	for(char *pFound = const_cast<char *>(str_find(pClan, CLAN_MARKER)); pFound != nullptr;
		pFound = const_cast<char *>(str_find(pClan, CLAN_MARKER)))
	{
		Found = true;
		const int Offset = pFound - pClan;
		memmove(pClan + Offset, pClan + Offset + MarkerLength, str_length(pClan + Offset + MarkerLength) + 1);
	}
	return Found;
}
