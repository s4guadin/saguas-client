#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_FOCUS_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_FOCUS_H

#include <game/client/component.h>

/* Saguas Focus Mode: hides distracting UI and visual effects while active. */
class CSaguasFocus : public CComponent
{
public:
	CSaguasFocus() = default;
	int Sizeof() const override { return sizeof(*this); }

	bool OnInput(const IInput::CEvent &Event) override;

	bool IsActive() const;
	bool HideHud() const;
	bool HideChat() const;
	bool HideMedia() const;
	bool HideSecondaryUi() const;
	bool HideNameplates() const;
	bool HideEffects() const;
	bool HideScoreboard() const;
	bool AutoReplyOnMention() const;
};

#endif
