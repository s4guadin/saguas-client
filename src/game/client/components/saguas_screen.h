#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_SCREEN_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_SCREEN_H

#include <game/client/component.h>

class CSaguasScreen : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }

	void BeginFrame();
	void PrepareComponent(const CComponent *pComponent);
	void BeginCursor();
	void EndCursor();

private:
	float ForcedAspect() const;

	bool m_RatioActive = false;
	bool m_Applied = false;
	bool m_CursorApplied = false;
};

#endif
