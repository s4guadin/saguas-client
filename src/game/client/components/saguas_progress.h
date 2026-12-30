#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_PROGRESS_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_PROGRESS_H

#include <base/vmath.h>

#include <game/client/component.h>

#include <cstdint>
#include <vector>

/* How far you are on the map, measured along the way to the finish line
 * (walls, freeze and teleporters count).
 * Drawn by CHud::RenderSaguasProgress. */
class CSaguasProgress : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }

	void OnMapLoad() override;
	void OnNewSnapshot() override;

	// False without a start and finish line, or when you are not playing.
	bool Available() const { return m_Available; }
	// The same, but also asks if it is turned on.
	bool Visible() const;
	float Progress() const { return m_Progress; }

private:
	void BuildDistances();
	int DistanceAt(vec2 Pos) const;

	// Cost of the way to the finish from every tile, -1 if there is none.
	std::vector<int> m_vDistances;
	int m_StartDistance = 0;
	bool m_Built = false;
	bool m_Available = false;
	float m_Progress = 0.0f;
};

#endif
