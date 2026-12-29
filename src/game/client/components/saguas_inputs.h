/* Saguas input prediction. The rendered tee is placed a fraction of a tick
   ahead of the regular prediction tick.

   The modes come from AClient, which ships without source code, so each
   setting here was written from what AClient says it does. */

#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_INPUTS_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_INPUTS_H

#include <base/vmath.h>

#include <generated/protocol.h>

class CGameClient;

enum
{
	SG_INPUTS_OFF = 0,
	SG_INPUTS_ACLIENT,
	SG_INPUTS_AX30,
	SG_INPUTS_AXV2,
	SG_INPUTS_AXV3,
	SG_INPUTS_LENGTH,
};

namespace SaguasInputs
{
	// Offset in ticks of the active input mode.
	float BaseAmount();

	// Offset in ticks used for the other tees. Modes without their own
	// setting for it fall back to BaseAmount().
	float OthersAmount();

	float LocalOffsetTicks(const CGameClient &GameClient);

	// Ticks the client has to predict beyond the regular prediction tick.
	int SelfTickOffset();
	int OthersTickOffset();

	bool Active();
	bool OthersEnabled();

	int PredictionTicks(float OffsetTicks);
	void ApplyOffset(float OffsetTicks, int &Tick, float &Intra);
	bool TryGetPredPos(const CGameClient &GameClient, int ClientId, int Tick, float Intra, int MaxTick, vec2 &OutPos);

	// Interpolation curve of the active mode: 0 = none, 1 = linear, 2 = cubic,
	// 3 = smooth. On aXv3 the first one is monotone instead of linear.
	int InterpolationMode();
	bool MonotoneInterpolation();

	// Stop the rendered tee at a wall instead of letting the offset put it
	// inside one. On aXv3 each axis is stopped on its own.
	bool CollisionClamp();
	bool AxisClamp();

	// Keeps track of how much the ping moves, for the modes that scale their
	// offset with it. Call once per frame.
	void UpdateJitter(const CGameClient &GameClient);

	float InterpolationAmount(float Fraction, float DeltaLength, bool Enable);
	vec2 Interpolate(vec2 PrevPos, vec2 CurPos, float Fraction, bool Enable);
	// Monotone cubic through the two middle points; never overshoots them.
	vec2 InterpolateMonotone(vec2 Before, vec2 PrevPos, vec2 CurPos, vec2 After, float Fraction);
} // namespace SaguasInputs

#endif // GAME_CLIENT_COMPONENTS_SAGUAS_INPUTS_H
