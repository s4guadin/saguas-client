#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_ALERTS_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_ALERTS_H

#include <base/types.h>
#include <base/vmath.h>

#include <game/client/component.h>

/* Saguas background alerts: notify when the local player unfreezes or is moved
 * while the game window is in the background. */
class CSaguasAlerts : public CComponent
{
public:
	CSaguasAlerts() = default;
	int Sizeof() const override { return sizeof(*this); }

	void OnRender() override;
	void OnStateChange(int NewState, int OldState) override;

private:
	void ResetBaseline();
	void ResetAll();
	void FireAlert(const char *pMessage);

	bool m_Initialized = false;
	bool m_WasActive = false;
	bool m_WasSpectating = false;
	bool m_LastFrozen = false;
	int m_LastLocalId = -1;
	int m_LastDummy = -1;
	int m_LastTile = -1;
	int m_LastRoundStartTick = -1;
	int m_LastGameTick = -1;
	unsigned m_LastMapCrc = 0;
	int m_LastMapSize = -1;
	int m_SnapshotCountSinceReset = 0;
	int64_t m_GraceUntil = 0;
	int64_t m_LastUnfreezeAlertTime = 0;
	int64_t m_LastTileAlertTime = 0;
	vec2 m_LastPos = vec2(0.0f, 0.0f);
};

#endif
