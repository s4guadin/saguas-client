/* Saguas input prediction. Ported from the AClient input prediction system. */

#include "saguas_inputs.h"

#include <base/math.h>

#include <engine/shared/config.h>

#include <game/client/gameclient.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>

namespace
{
	struct CMode
	{
		int *m_pAmount;
		int *m_pOthers;
		int *m_pOthersAmount;
		int *m_pInterpolation;
		// Fixed percentage added to the offset, or a factor that follows the ping.
		int *m_pLatencyComp;
		int *m_pAdaptiveJitter;
		int *m_pCollisionClamp;
	};

	const CMode *ActiveMode()
	{
		static CMode s_Aclient = {&g_Config.m_SgAclientInputAmount, &g_Config.m_SgAclientInputOthers,
			&g_Config.m_SgAclientInputOthersAmount, &g_Config.m_SgAclientInputInterpolation,
			&g_Config.m_SgAclientInputLatencyComp, nullptr, nullptr};
		static CMode s_Ax30 = {&g_Config.m_SgAx30InputAmount, &g_Config.m_SgAx30InputOthers,
			&g_Config.m_SgAx30InputOthersAmount, &g_Config.m_SgAx30InputInterpolation,
			nullptr, &g_Config.m_SgAx30AdaptiveJitter, &g_Config.m_SgAx30CollisionClamp};
		static CMode s_Axv2 = {&g_Config.m_SgAxv2InputAmount, &g_Config.m_SgAxv2InputOthers,
			&g_Config.m_SgAxv2InputOthersAmount, &g_Config.m_SgAxv2InputInterpolation,
			nullptr, &g_Config.m_SgAxv2AdaptiveJitter, &g_Config.m_SgAxv2CollisionClamp};
		static CMode s_Axv3 = {&g_Config.m_SgAxv3InputAmount, &g_Config.m_SgAxv3InputOthers,
			&g_Config.m_SgAxv3InputOthersAmount, &g_Config.m_SgAxv3InputInterpolation,
			nullptr, &g_Config.m_SgAxv3AdaptiveJitter, &g_Config.m_SgAxv3CollisionClamp};

		switch(g_Config.m_SgInputs)
		{
		case SG_INPUTS_ACLIENT: return &s_Aclient;
		case SG_INPUTS_AX30: return &s_Ax30;
		case SG_INPUTS_AXV2: return &s_Axv2;
		case SG_INPUTS_AXV3: return &s_Axv3;
		default: return nullptr;
		}
	}

	// How much the ping has been moving around lately, as a factor of 1.0 to 1.5.
	float s_JitterFactor = 1.0f;

	float ScaleOffset(const CMode &Mode, int Amount)
	{
		float Offset = Amount / 100.0f;
		if(Mode.m_pLatencyComp && *Mode.m_pLatencyComp > 0)
			Offset *= 1.0f + (*Mode.m_pLatencyComp / 100.0f);
		if(Mode.m_pAdaptiveJitter && *Mode.m_pAdaptiveJitter != 0)
			Offset *= s_JitterFactor;
		return Offset;
	}

	// One axis of a monotone cubic (PCHIP): the curve never leaves the range of
	// the two points it runs between, so the tee cannot overshoot and come back.
	float MonotoneAxis(float P0, float P1, float P2, float P3, float T)
	{
		const float D1 = P2 - P1;
		float M1 = (P2 - P0) * 0.5f;
		float M2 = (P3 - P1) * 0.5f;
		if(absolute(D1) < 0.0001f)
		{
			M1 = 0.0f;
			M2 = 0.0f;
		}
		else
		{
			// Drop any tangent that points the other way, which is what keeps
			// the curve monotone.
			if(M1 * D1 < 0.0f)
				M1 = 0.0f;
			if(M2 * D1 < 0.0f)
				M2 = 0.0f;
			M1 = std::clamp(M1, -3.0f * absolute(D1), 3.0f * absolute(D1));
			M2 = std::clamp(M2, -3.0f * absolute(D1), 3.0f * absolute(D1));
		}

		const float T2 = T * T;
		const float T3 = T2 * T;
		return (2.0f * T3 - 3.0f * T2 + 1.0f) * P1 + (T3 - 2.0f * T2 + T) * M1 + (-2.0f * T3 + 3.0f * T2) * P2 + (T3 - T2) * M2;
	}
} // namespace

void SaguasInputs::UpdateJitter(const CGameClient &GameClient)
{
	static int s_aPings[32] = {0};
	static int s_Count = 0;
	static int s_Next = 0;
	static int s_LastTick = -1;

	const CNetObj_PlayerInfo *pInfo = GameClient.m_Snap.m_pLocalInfo;
	const int Tick = GameClient.Client()->GameTick(g_Config.m_ClDummy);
	if(!pInfo || Tick == s_LastTick)
		return;
	s_LastTick = Tick;

	s_aPings[s_Next] = std::clamp(pInfo->m_Latency, 0, 999);
	s_Next = (s_Next + 1) % (int)std::size(s_aPings);
	if(s_Count < (int)std::size(s_aPings))
		s_Count++;

	if(s_Count < 4)
	{
		s_JitterFactor = 1.0f;
		return;
	}

	int Sum = 0;
	for(int i = 0; i < s_Count; i++)
		Sum += s_aPings[i];
	const float Mean = Sum / (float)s_Count;

	float Deviation = 0.0f;
	for(int i = 0; i < s_Count; i++)
		Deviation += absolute(s_aPings[i] - Mean);
	Deviation /= (float)s_Count;

	// 40 ms of swing is treated as the worst case worth compensating for.
	s_JitterFactor = 1.0f + std::clamp(Deviation / 40.0f, 0.0f, 0.5f);
}

float SaguasInputs::BaseAmount()
{
	const CMode *pMode = ActiveMode();
	if(!pMode)
		return 0.0f;
	return ScaleOffset(*pMode, *pMode->m_pAmount);
}

float SaguasInputs::OthersAmount()
{
	const CMode *pMode = ActiveMode();
	if(!pMode || *pMode->m_pOthersAmount <= 0)
		return BaseAmount();
	return ScaleOffset(*pMode, *pMode->m_pOthersAmount);
}

float SaguasInputs::LocalOffsetTicks(const CGameClient &GameClient)
{
	(void)GameClient;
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
	return PredictionTicks(BaseAmount());
}

int SaguasInputs::OthersTickOffset()
{
	if(!OthersEnabled())
		return 0;
	return PredictionTicks(OthersAmount());
}

bool SaguasInputs::Active()
{
	return ActiveMode() != nullptr && BaseAmount() > 0.0f;
}

bool SaguasInputs::OthersEnabled()
{
	const CMode *pMode = ActiveMode();
	return Active() && pMode && *pMode->m_pOthers != 0;
}

int SaguasInputs::InterpolationMode()
{
	const CMode *pMode = ActiveMode();
	return pMode ? *pMode->m_pInterpolation : 0;
}

bool SaguasInputs::MonotoneInterpolation()
{
	return g_Config.m_SgInputs == SG_INPUTS_AXV3 && g_Config.m_SgAxv3InputInterpolation == 1;
}

bool SaguasInputs::CollisionClamp()
{
	const CMode *pMode = ActiveMode();
	return pMode && pMode->m_pCollisionClamp && *pMode->m_pCollisionClamp != 0;
}

bool SaguasInputs::AxisClamp()
{
	return g_Config.m_SgInputs == SG_INPUTS_AXV3 && CollisionClamp();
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

float SaguasInputs::InterpolationAmount(float Fraction, float DeltaLength, bool Enable)
{
	const int Mode = InterpolationMode();
	if(!Enable || Mode <= 0)
		return Fraction;

	const float T = std::clamp(Fraction, 0.0f, 1.0f);
	const float T2 = T * T;
	const float CubicT = 3.0f * T2 - 2.0f * T2 * T;
	switch(std::clamp(Mode, 1, 3))
	{
	case 2:
		return CubicT;
	case 3:
		return mix(T, CubicT, std::clamp(DeltaLength / 1000.0f, 0.0f, 1.0f));
	default:
		return T;
	}
}

vec2 SaguasInputs::Interpolate(vec2 PrevPos, vec2 CurPos, float Fraction, bool Enable)
{
	return mix(PrevPos, CurPos, InterpolationAmount(Fraction, length(CurPos - PrevPos), Enable));
}

vec2 SaguasInputs::InterpolateMonotone(vec2 Before, vec2 PrevPos, vec2 CurPos, vec2 After, float Fraction)
{
	const float T = std::clamp(Fraction, 0.0f, 1.0f);
	return vec2(
		MonotoneAxis(Before.x, PrevPos.x, CurPos.x, After.x, T),
		MonotoneAxis(Before.y, PrevPos.y, CurPos.y, After.y, T));
}
