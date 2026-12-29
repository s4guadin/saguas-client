#include "saguas_progress.h"

#include <base/log.h>
#include <base/math.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/shared/config.h>

#include <generated/protocol.h>

#include <game/client/gameclient.h>
#include <game/collision.h>
#include <game/mapitems.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

namespace
{
	constexpr int COST_STRAIGHT = 10;
	constexpr int COST_DIAGONAL = 14;
	constexpr int COST_FREEZE = 6; // extra: the way around freeze is preferred
	constexpr int MAX_COST = COST_DIAGONAL + COST_FREEZE;
} // namespace

void CSaguasProgress::OnMapLoad()
{
	m_vDistances.clear();
	m_StartDistance = 0;
	m_Built = false;
	m_Available = false;
	m_Progress = 0.0f;
}

// Walks from the finish line back to the whole map.
void CSaguasProgress::BuildDistances()
{
	m_Built = true;
	const CCollision *pCollision = Collision();
	const int Width = pCollision->GetWidth();
	const int Height = pCollision->GetHeight();
	const int Size = Width * Height;
	if(Size <= 0)
		return;
	const auto StartTime = time_get_nanoseconds();

	enum
	{
		BLOCKED = 1,
		FREEZE = 2,
		TELEPORT = 4,
	};
	std::vector<unsigned char> vFlags(Size, 0);
	std::vector<int> vStarts;
	// Costs are small, so a ring of buckets replaces a priority queue.
	std::array<std::vector<int>, MAX_COST + 1> avBuckets;
	std::map<int, std::vector<int>> TeleIns; // by number
	std::map<int, std::vector<int>> TeleOutNumbers; // by tile
	m_vDistances.assign(Size, -1);

	for(int Index = 0; Index < Size; Index++)
	{
		const int aTiles[] = {pCollision->GetTileIndex(Index), pCollision->GetFrontTileIndex(Index)};
		const auto Has = [&](int Tile) { return aTiles[0] == Tile || aTiles[1] == Tile; };
		if(Has(TILE_SOLID) || Has(TILE_NOHOOK) || Has(TILE_DEATH))
		{
			vFlags[Index] = BLOCKED;
			continue;
		}
		if(Has(TILE_FREEZE) || Has(TILE_DFREEZE) || Has(TILE_LFREEZE))
			vFlags[Index] |= FREEZE;
		const int Teleport = std::max(pCollision->IsTeleport(Index), pCollision->IsEvilTeleport(Index));
		if(Teleport > 0)
		{
			vFlags[Index] |= TELEPORT;
			TeleIns[Teleport].push_back(Index);
		}
		if(Has(TILE_START))
			vStarts.push_back(Index);
		if(Has(TILE_FINISH))
		{
			m_vDistances[Index] = 0;
			avBuckets[0].push_back(Index);
		}
	}
	if(avBuckets[0].empty() || vStarts.empty())
	{
		m_vDistances.clear();
		return;
	}
	for(const auto &[Number, vTiles] : TeleIns)
	{
		for(const vec2 &Out : Collision()->TeleOuts(Number - 1))
		{
			const int X = std::clamp((int)(Out.x / 32.0f), 0, Width - 1);
			const int Y = std::clamp((int)(Out.y / 32.0f), 0, Height - 1);
			TeleOutNumbers[Y * Width + X].push_back(Number);
		}
	}

	const auto Reach = [&](int Index, int Distance) {
		if(m_vDistances[Index] >= 0 && m_vDistances[Index] <= Distance)
			return;
		m_vDistances[Index] = Distance;
		avBuckets[Distance % avBuckets.size()].push_back(Index);
	};
	int Empty = 0;
	for(int Distance = 0; Empty <= MAX_COST; Distance++)
	{
		std::vector<int> &vBucket = avBuckets[Distance % avBuckets.size()];
		Empty = vBucket.empty() ? Empty + 1 : 0;
		for(size_t i = 0; i < vBucket.size(); i++)
		{
			const int Index = vBucket[i];
			if(m_vDistances[Index] != Distance)
				continue; // a shorter way was found meanwhile

			if(const auto It = TeleOutNumbers.find(Index); It != TeleOutNumbers.end())
			{
				for(const int Number : It->second)
					for(const int In : TeleIns[Number])
						Reach(In, Distance + 1);
			}

			const int X = Index % Width;
			const int Y = Index / Width;
			for(int DirY = -1; DirY <= 1; DirY++)
			{
				for(int DirX = -1; DirX <= 1; DirX++)
				{
					const int NextX = X + DirX;
					const int NextY = Y + DirY;
					if((DirX == 0 && DirY == 0) || NextX < 0 || NextX >= Width || NextY < 0 || NextY >= Height)
						continue;
					const int Next = NextY * Width + NextX;
					// Teleporters are only left through their exit.
					if((vFlags[Next] & (BLOCKED | TELEPORT)) != 0)
						continue;
					const bool Diagonal = DirX != 0 && DirY != 0;
					if(Diagonal && ((vFlags[Y * Width + NextX] | vFlags[NextY * Width + X]) & BLOCKED) != 0)
						continue;
					Reach(Next, Distance + (Diagonal ? COST_DIAGONAL : COST_STRAIGHT) + ((vFlags[Next] & FREEZE) != 0 ? COST_FREEZE : 0));
				}
			}
		}
		vBucket.clear();
	}

	// The middle one: a stray start tile elsewhere must not change the scale.
	std::vector<int> vStartDistances;
	for(const int Index : vStarts)
		if(m_vDistances[Index] > 0)
			vStartDistances.push_back(m_vDistances[Index]);
	if(vStartDistances.empty())
	{
		m_vDistances.clear();
		log_info("saguas/progress", "no way from start to finish on this map");
		return;
	}
	std::nth_element(vStartDistances.begin(), vStartDistances.begin() + vStartDistances.size() / 2, vStartDistances.end());
	m_StartDistance = vStartDistances[vStartDistances.size() / 2];
	log_info("saguas/progress", "way to the finish: %d tiles, map %dx%d, %d ms", m_StartDistance / COST_STRAIGHT, Width, Height, (int)std::chrono::duration_cast<std::chrono::milliseconds>(time_get_nanoseconds() - StartTime).count());
}

int CSaguasProgress::DistanceAt(vec2 Pos) const
{
	const int Width = Collision()->GetWidth();
	const int Height = Collision()->GetHeight();
	const int X = (int)std::floor(Pos.x / 32.0f);
	const int Y = (int)std::floor(Pos.y / 32.0f);
	int Best = -1;
	// The tee is wider than its tile and can stand partly over a blocked one.
	for(int Radius = 0; Radius <= 1 && Best < 0; Radius++)
	{
		for(int TileY = std::max(0, Y - Radius); TileY <= std::min(Height - 1, Y + Radius); TileY++)
		{
			for(int TileX = std::max(0, X - Radius); TileX <= std::min(Width - 1, X + Radius); TileX++)
			{
				const int Distance = m_vDistances[TileY * Width + TileX];
				if(Distance >= 0 && (Best < 0 || Distance < Best))
					Best = Distance;
			}
		}
	}
	return Best;
}

CSaguasProgress::SBest CSaguasProgress::Best() const
{
	const auto It = m_Bests.find(GameClient()->Map()->BaseName());
	return It == m_Bests.end() ? SBest() : It->second;
}

bool CSaguasProgress::Visible() const
{
	return m_Available && g_Config.m_SgMapProgress != 0;
}

void CSaguasProgress::OnNewSnapshot()
{
	m_Available = false;
	// The automatic vote needs it too, see CVoting::SaguasAutoVote.
	if((g_Config.m_SgMapProgress == 0 && g_Config.m_SgAutoVoteNoMap == 0) || Client()->State() != IClient::STATE_ONLINE)
		return;
	const CGameClient::CSnapState &Snap = GameClient()->m_Snap;
	// Fast practice shows a local world, not your run.
	if(Snap.m_pLocalCharacter == nullptr || Snap.m_SpecInfo.m_Active || GameClient()->m_SaguasPractice.IsActive())
		return;
	if(!m_Built)
		BuildDistances();
	if(m_vDistances.empty())
		return;

	const int Distance = DistanceAt(vec2(Snap.m_pLocalCharacter->m_X, Snap.m_pLocalCharacter->m_Y));
	if(Distance >= 0)
		m_Progress = std::clamp(1.0f - (float)Distance / (float)m_StartDistance, 0.0f, 1.0f);
	m_Available = true;

	// Only runs count: not before the start, not with the server's /practice.
	const auto &Character = Snap.m_aCharacters[Snap.m_LocalClientId];
	const bool ServerPractice = Character.m_HasExtendedDisplayInfo && (Character.m_ExtendedData.m_Flags & CHARACTERFLAG_PRACTICE_MODE) != 0;
	if(Distance >= 0 && GameClient()->LastRaceTick() >= 0 && !ServerPractice)
	{
		SBest &Best = m_Bests[GameClient()->Map()->BaseName()];
		Best.m_Progress = std::max(Best.m_Progress, m_Progress);
	}
}

void CSaguasProgress::OnMessage(int MsgType, void *pRawMsg)
{
	if(MsgType != NETMSGTYPE_SV_RACEFINISH || Client()->State() != IClient::STATE_ONLINE || GameClient()->m_SuppressEvents)
		return;
	const CNetMsg_Sv_RaceFinish *pMsg = (const CNetMsg_Sv_RaceFinish *)pRawMsg;
	if(pMsg->m_ClientId != GameClient()->m_Snap.m_LocalClientId || pMsg->m_Time <= 0)
		return;
	SBest &Best = m_Bests[GameClient()->Map()->BaseName()];
	Best.m_Progress = 1.0f;
	if(Best.m_TimeMs < 0 || pMsg->m_Time < Best.m_TimeMs)
		Best.m_TimeMs = pMsg->m_Time;
}
