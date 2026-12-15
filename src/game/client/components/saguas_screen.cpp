/* Saguas screen ratio: stretch the game world without distorting the UI. */

#include "saguas_screen.h"

#include <engine/graphics.h>
#include <engine/shared/config.h>

#include <game/client/gameclient.h>

float CSaguasScreen::ForcedAspect() const
{
	const float WindowAspect = (float)Graphics()->ScreenWidth() / (float)Graphics()->ScreenHeight();
	return WindowAspect * (float)g_Config.m_SgScreenRatio / 100.0f;
}

void CSaguasScreen::BeginFrame()
{
	const int State = Client()->State();
	const bool GameActive = State == IClient::STATE_ONLINE || State == IClient::STATE_DEMOPLAYBACK;
	m_RatioActive = g_Config.m_SgScreenRatioMode != 0 && g_Config.m_SgScreenRatio != 100 && GameActive && !GameClient()->m_Menus.IsActive();
	m_CursorApplied = false;

	if(!m_RatioActive)
	{
		Graphics()->SetScreenAspectOverride(0.0f);
		m_Applied = false;
		return;
	}

	Graphics()->SetScreenAspectOverride(ForcedAspect());
	m_Applied = true;
}

void CSaguasScreen::PrepareComponent(const CComponent *pComponent)
{
	if(!m_Applied)
		return;

	if(pComponent == &GameClient()->m_FreezeBars || pComponent == &GameClient()->m_Hud || pComponent == &GameClient()->m_Menus)
	{
		Graphics()->SetScreenAspectOverride(0.0f);
		m_Applied = false;
	}
}

void CSaguasScreen::BeginCursor()
{
	if(!m_RatioActive)
		return;

	Graphics()->SetScreenAspectOverride(ForcedAspect());
	m_CursorApplied = true;
}

void CSaguasScreen::EndCursor()
{
	if(!m_CursorApplied)
		return;

	Graphics()->SetScreenAspectOverride(0.0f);
	m_CursorApplied = false;
}
