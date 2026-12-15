/* Saguas input prediction modes.
   Ported from BestClient's input prediction system. */

#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_INPUTS_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_INPUTS_H

#include <base/vmath.h>

#include <generated/protocol.h>

class CGameClient;

enum
{
	SG_INPUTS_OFF = 0,
	SG_INPUTS_FAST,
	SG_INPUTS_BEST,
	SG_INPUTS_SAIKO,
	SG_INPUTS_DELTA,
	SG_INPUTS_F,
	SG_INPUTS_CLOUD,
	SG_INPUTS_MEOW,
	SG_INPUTS_SNOW,
	SG_INPUTS_NEXT,
	SG_INPUTS_LENGTH,
};

namespace SaguasInputs
{
	// Offset in ticks of the active input mode, without hook adjustments.
	float BaseAmount();

	// Offset in ticks for the local tee, including the Snow hook amount.
	float LocalOffsetTicks(const CGameClient &GameClient);

	// Ticks the client has to predict beyond the regular prediction tick.
	int SelfTickOffset();
	int OthersTickOffset();

	bool Active();
	bool OthersEnabled();
	bool CloudMode();

	int PredictionTicks(float OffsetTicks);
	void ApplyOffset(float OffsetTicks, int &Tick, float &Intra);
	bool TryGetPredPos(const CGameClient &GameClient, int ClientId, int Tick, float Intra, int MaxTick, vec2 &OutPos);

	float BestInterpolationAmount(float Fraction, float DeltaLength, bool Enable);
	vec2 BestInterpolate(vec2 PrevPos, vec2 CurPos, float Fraction, bool Enable);
} // namespace SaguasInputs

#endif // GAME_CLIENT_COMPONENTS_SAGUAS_INPUTS_H
