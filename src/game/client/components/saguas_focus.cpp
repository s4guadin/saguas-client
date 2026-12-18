#include "saguas_focus.h"

#include <engine/keys.h>
#include <engine/shared/config.h>

#include <game/client/components/binds.h>
#include <game/client/gameclient.h>

bool CSaguasFocus::IsActive() const
{
	return g_Config.m_SgFocusActive != 0;
}

bool CSaguasFocus::HideHud() const
{
	return IsActive() && g_Config.m_SgFocusHideHud != 0;
}

bool CSaguasFocus::HideChat() const
{
	return IsActive() && g_Config.m_SgFocusHideChat != 0;
}

bool CSaguasFocus::HideMedia() const
{
	return IsActive() && g_Config.m_SgFocusHideMedia != 0;
}

bool CSaguasFocus::HideSecondaryUi() const
{
	return IsActive() && g_Config.m_SgFocusHideSecondary != 0;
}

bool CSaguasFocus::HideNameplates() const
{
	return IsActive() && g_Config.m_SgFocusHideNameplates != 0;
}

bool CSaguasFocus::HideEffects() const
{
	return IsActive() && g_Config.m_SgFocusHideEffects != 0;
}

bool CSaguasFocus::HideScoreboard() const
{
	return IsActive() && g_Config.m_SgFocusHideScoreboard != 0;
}

bool CSaguasFocus::AutoReplyOnMention() const
{
	return HideChat() && g_Config.m_SgFocusAutoReply != 0;
}

bool CSaguasFocus::OnInput(const IInput::CEvent &Event)
{
	if((Event.m_Flags & IInput::FLAG_PRESS) == 0)
		return false;
	if(g_Config.m_SgFocusKey == KEY_UNKNOWN || Event.m_Key != g_Config.m_SgFocusKey)
		return false;
	if(GameClient()->m_KeyBinder.IsActive() || GameClient()->m_Menus.IsActive() ||
		GameClient()->m_Chat.IsActive() || GameClient()->m_GameConsole.IsActive())
	{
		return false;
	}

	const int KeyModifierMask = CBinds::GetModifierMaskOfKey(Event.m_Key);
	const int ModifierMask = CBinds::GetModifierMask(Input()) & ~KeyModifierMask;
	if(ModifierMask != g_Config.m_SgFocusKeyModifier)
		return false;

	g_Config.m_SgFocusActive ^= 1;
	return true;
}
