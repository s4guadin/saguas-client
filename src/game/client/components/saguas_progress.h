#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_PROGRESS_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_PROGRESS_H

#include <base/vmath.h>

#include <game/client/component.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

/* How far you are on the map, measured along the way to the finish line
 * (walls, freeze and teleporters count), and your best of this session.
 * Drawn by CHud::RenderSaguasProgress. */
class CSaguasProgress : public CComponent
{
public:
	struct SBest
	{
		float m_Progress = 0.0f; // 0 to 1
		int m_TimeMs = -1; // best finish, -1 without one
	};

	int Sizeof() const override { return sizeof(*this); }

	void OnMapLoad() override;
	void OnNewSnapshot() override;
	void OnMessage(int MsgType, void *pRawMsg) override;

	// False without a start and finish line, or when you are not playing.
	bool Available() const { return m_Available; }
	// The same, but also asks if the bar is turned on.
	bool Visible() const;
	float Progress() const { return m_Progress; }
	SBest Best() const;

private:
	void BuildDistances();
	int DistanceAt(vec2 Pos) const;

	// Cost of the way to the finish from every tile, -1 if there is none.
	std::vector<int> m_vDistances;
	int m_StartDistance = 0;
	bool m_Built = false;
	bool m_Available = false;
	float m_Progress = 0.0f;
	// Per map, kept until the client is closed.
	std::map<std::string, SBest> m_Bests;
};

#endif
