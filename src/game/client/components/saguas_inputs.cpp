/* Saguas input prediction modes.
   Ported from BestClient's input prediction system. */

#include "saguas_inputs.h"

#include <base/math.h>

#include <engine/shared/config.h>

#include <game/client/gameclient.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
	bool HookActive(const CCharacterCore &Core)
	{
		return Core.m_HookState != HOOK_IDLE && Core.m_HookState != HOOK_RETRACTED;
	}

	bool SnapHookActive(const CNetObj_Character &Char)
	{
		return Char.m_HookState != HOOK_IDLE && Char.m_HookState != HOOK_RETRACTED;
	}

	float SnowHookAmountTicks()
	{
		return g_Config.m_SgSnowInputHookAmount / 20.0f;
	}

	bool LocalHookActive(const CGameClient &GameClient)
	{
		const int ClientId = GameClient.m_Snap.m_LocalClientId;
		if(ClientId < 0 || ClientId >= MAX_CLIENTS)
			return false;

		const CGameClient::CClientData &Data = GameClient.m_aClients[ClientId];
		if(HookActive(Data.m_Predicted) || HookActive(Data.m_PrevPredicted))
			return true;

		const CNetObj_Character &Cur = GameClient.m_Snap.m_aCharacters[ClientId].m_Cur;
		const CNetObj_Character &Prev = GameClient.m_Snap.m_aCharacters[ClientId].m_Prev;
		return SnapHookActive(Cur) || SnapHookActive(Prev);
	}
} // namespace

float SaguasInputs::BaseAmount()
{
	switch(g_Config.m_SgInputs)
	{
	case SG_INPUTS_FAST:
		return g_Config.m_SgFastInputAmount / 20.0f;
	case SG_INPUTS_BEST:
	{
		float Offset = g_Config.m_SgBestInputAmount / 100.0f;
		if(g_Config.m_SgBestInputSmoothing > 0)
			Offset *= 1.0f - (g_Config.m_SgBestInputSmoothing / 200.0f);
		if(g_Config.m_SgBestInputLatencyComp > 0)
			Offset *= 1.0f + (g_Config.m_SgBestInputLatencyComp / 100.0f);
		return Offset;
	}
	case SG_INPUTS_SAIKO:
		return g_Config.m_SgSaikoInputAmount / 100.0f;
	case SG_INPUTS_DELTA:
		return g_Config.m_SgDeltaInputAmount / 100.0f;
	case SG_INPUTS_F:
		return g_Config.m_SgFInputAmount / 1000.0f;
	case SG_INPUTS_CLOUD:
		return g_Config.m_SgCloudInputAmount / 100.0f;
	case SG_INPUTS_MEOW:
		return g_Config.m_SgMeowInputAmount / 1000000.0f;
	case SG_INPUTS_SNOW:
		return g_Config.m_SgSnowInputAmount / 100.0f;
	case SG_INPUTS_NEXT:
		return g_Config.m_SgNextInputAmount / 100.0f;
	default:
		return 0.0f;
	}
}

float SaguasInputs::LocalOffsetTicks(const CGameClient &GameClient)
{
	if(g_Config.m_SgInputs == SG_INPUTS_SNOW && g_Config.m_SgSnowInputHookAmountEnabled && LocalHookActive(GameClient))
		return SnowHookAmountTicks();
	return BaseAmount();
}

int SaguasInputs::PredictionTicks(float OffsetTicks)
{
	if(OffsetTicks <= 0.0f)
		return 0;
	return (int)std::ceil(OffsetTicks);
}

int SaguasInputs::SelfTickOffset()
{
	float Amount = BaseAmount();
	if(g_Config.m_SgInputs == SG_INPUTS_SNOW && g_Config.m_SgSnowInputHookAmountEnabled)
		Amount = std::max(Amount, SnowHookAmountTicks());
	return PredictionTicks(Amount);
}

int SaguasInputs::OthersTickOffset()
{
	if(!OthersEnabled())
		return 0;
	return PredictionTicks(BaseAmount());
}

bool SaguasInputs::Active()
{
	return g_Config.m_SgInputs != SG_INPUTS_OFF && BaseAmount() > 0.0f;
}

bool SaguasInputs::OthersEnabled()
{
	if(!Active())
		return false;

	switch(g_Config.m_SgInputs)
	{
	case SG_INPUTS_FAST: return g_Config.m_SgFastInputOthers != 0;
	case SG_INPUTS_BEST: return g_Config.m_SgBestInputOthers != 0;
	case SG_INPUTS_SAIKO: return g_Config.m_SgSaikoInputOthers != 0;
	case SG_INPUTS_DELTA: return g_Config.m_SgDeltaInputOthers != 0;
	case SG_INPUTS_F: return g_Config.m_SgFInputOthers != 0;
	case SG_INPUTS_CLOUD: return g_Config.m_SgCloudInputOthers != 0;
	case SG_INPUTS_MEOW: return g_Config.m_SgMeowInputOthers != 0;
	case SG_INPUTS_SNOW: return g_Config.m_SgSnowInputOthers != 0;
	case SG_INPUTS_NEXT: return g_Config.m_SgNextInputOthers != 0;
	default: return false;
	}
}

bool SaguasInputs::CloudMode()
{
	return g_Config.m_SgInputs == SG_INPUTS_CLOUD;
}

void SaguasInputs::ApplyOffset(float OffsetTicks, int &Tick, float &Intra)
{
	if(OffsetTicks <= 0.0f)
		return;

	const int WholeTicks = (int)OffsetTicks;
	const float OffsetIntra = OffsetTicks - WholeTicks;

	const float CombinedIntra = Intra + OffsetIntra;
	const int CarryOverTicks = (int)CombinedIntra;

	Tick += WholeTicks + CarryOverTicks;
	Intra = CombinedIntra - CarryOverTicks;
}

bool SaguasInputs::TryGetPredPos(const CGameClient &GameClient, int ClientId, int Tick, float Intra, int MaxTick, vec2 &OutPos)
{
	if(Tick <= 0 || Tick > MaxTick)
		return false;

	const CGameClient::CClientData &Data = GameClient.m_aClients[ClientId];
	const int PrevIndex = (Tick - 1) % (int)std::size(Data.m_aPredTick);
	const int Index = Tick % (int)std::size(Data.m_aPredTick);
	if(Data.m_aPredTick[PrevIndex] != Tick - 1 || Data.m_aPredTick[Index] != Tick)
		return false;

	OutPos = mix(Data.m_aPredPos[PrevIndex], Data.m_aPredPos[Index], Intra);
	return true;
}

float SaguasInputs::BestInterpolationAmount(float Fraction, float DeltaLength, bool Enable)
{
	if(!Enable)
		return Fraction;

	const float T = std::clamp(Fraction, 0.0f, 1.0f);
	const float T2 = T * T;
	const float CubicT = 3.0f * T2 - 2.0f * T2 * T;
	switch(std::clamp(g_Config.m_SgBestInputInterpolation, 1, 3))
	{
	case 2:
		return CubicT;
	case 3:
		return mix(T, CubicT, std::clamp(DeltaLength / 1000.0f, 0.0f, 1.0f));
	default:
		return T;
	}
}

vec2 SaguasInputs::BestInterpolate(vec2 PrevPos, vec2 CurPos, float Fraction, bool Enable)
{
	return mix(PrevPos, CurPos, BestInterpolationAmount(Fraction, length(CurPos - PrevPos), Enable));
}
