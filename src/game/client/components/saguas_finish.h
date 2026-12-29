#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_FINISH_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_FINISH_H

#include <base/vmath.h>

#include <engine/shared/protocol.h>

#include <game/client/component.h>

#include <vector>

/* Changes your name when you come close to the finish line, so the rank is
 * saved under the name you want, and puts the old one back once you are far
 * from it again. The finish tiles are read from the map when it loads. */
class CSaguasFinish : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }

	void OnMapLoad() override;
	void OnRender() override;
	void OnStateChange(int NewState, int OldState) override;

	bool HasFinishLine() const { return !m_vFinishTiles.empty(); }
	bool Renamed() const { return m_Renamed; }

private:
	void Rename(const char *pName);
	void Restore();

	std::vector<vec2> m_vFinishTiles;
	bool m_Renamed = false;
	char m_aOldName[MAX_NAME_LENGTH] = "";
	int64_t m_NextCheck = 0;
	int64_t m_NextChange = 0;
};

#endif
