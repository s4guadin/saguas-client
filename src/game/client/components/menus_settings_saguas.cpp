/* Saguas settings tab: input prediction, client badge, Twitch, KoG stats and screen. */

#include "menus.h"
#include "menus_style.h"

#include <base/str.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <game/client/components/saguas_inputs.h>
#include <game/client/components/saguas_kog.h>
#include <game/client/gameclient.h>
#include <game/client/lineinput.h>
#include <game/client/ui.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <vector>

namespace
{
	int *ModeAmount(int Mode)
	{
		switch(Mode)
		{
		case SG_INPUTS_FAST: return &g_Config.m_SgFastInputAmount;
		case SG_INPUTS_BEST: return &g_Config.m_SgBestInputAmount;
		case SG_INPUTS_SAIKO: return &g_Config.m_SgSaikoInputAmount;
		case SG_INPUTS_DELTA: return &g_Config.m_SgDeltaInputAmount;
		case SG_INPUTS_F: return &g_Config.m_SgFInputAmount;
		case SG_INPUTS_CLOUD: return &g_Config.m_SgCloudInputAmount;
		case SG_INPUTS_MEOW: return &g_Config.m_SgMeowInputAmount;
		case SG_INPUTS_SNOW: return &g_Config.m_SgSnowInputAmount;
		case SG_INPUTS_NEXT: return &g_Config.m_SgNextInputAmount;
		default: return nullptr;
		}
	}

	int *ModeOthers(int Mode)
	{
		switch(Mode)
		{
		case SG_INPUTS_FAST: return &g_Config.m_SgFastInputOthers;
		case SG_INPUTS_BEST: return &g_Config.m_SgBestInputOthers;
		case SG_INPUTS_SAIKO: return &g_Config.m_SgSaikoInputOthers;
		case SG_INPUTS_DELTA: return &g_Config.m_SgDeltaInputOthers;
		case SG_INPUTS_F: return &g_Config.m_SgFInputOthers;
		case SG_INPUTS_CLOUD: return &g_Config.m_SgCloudInputOthers;
		case SG_INPUTS_MEOW: return &g_Config.m_SgMeowInputOthers;
		case SG_INPUTS_SNOW: return &g_Config.m_SgSnowInputOthers;
		case SG_INPUTS_NEXT: return &g_Config.m_SgNextInputOthers;
		default: return nullptr;
		}
	}

	void DefaultModeAmount(int Mode)
	{
		int *pValue = ModeAmount(Mode);
		if(!pValue || *pValue != 0)
			return;

		switch(Mode)
		{
		case SG_INPUTS_FAST: *pValue = 20; break;
		case SG_INPUTS_BEST: *pValue = 100; break;
		case SG_INPUTS_SAIKO: *pValue = 100; break;
		case SG_INPUTS_DELTA: *pValue = 100; break;
		case SG_INPUTS_F: *pValue = 1000; break;
		case SG_INPUTS_CLOUD: *pValue = 100; break;
		case SG_INPUTS_MEOW: *pValue = 500000; break;
		case SG_INPUTS_SNOW: *pValue = 100; break;
		case SG_INPUTS_NEXT: *pValue = 100; break;
		default: break;
		}
	}

	void SaguasToggleRow(CUi *pUi, ITextRender *pTextRender, const void *pId, const CUIRect *pRect, const char *pLabel, int *pValue, bool Enabled)
	{
		CUIRect Card = *pRect;
		if(Enabled && pUi->DoButtonLogic(pId, *pValue, &Card, BUTTONFLAG_LEFT))
			*pValue = *pValue ? 0 : 1;

		const bool On = *pValue != 0;
		const bool Hovered = Enabled && (pUi->HotItem() == pId || pUi->CheckActiveItem(pId));
		MenuStyle::PanelBorder(Card, Hovered ? ColorRGBA(0.10f, 0.14f, 0.22f, 0.97f) : MenuStyle::SurfaceElevated, 6.0f);

		CUIRect Bar = Card;
		Bar.x += 1.0f;
		Bar.w = 3.0f;
		Bar.y += 6.0f;
		Bar.h = std::max(0.0f, Bar.h - 12.0f);
		const ColorRGBA BarColor = !Enabled ? ColorRGBA(0.14f, 0.18f, 0.27f, 0.7f) : (On ? MenuStyle::Accent : MenuStyle::Border);
		Bar.Draw(BarColor, IGraphics::CORNER_ALL, 1.5f);

		constexpr float SwitchW = 32.0f;
		constexpr float SwitchH = 16.0f;
		CUIRect Switch;
		Switch.w = SwitchW;
		Switch.h = SwitchH;
		Switch.x = Card.x + Card.w - 10.0f - SwitchW;
		Switch.y = Card.y + (Card.h - SwitchH) / 2.0f;

		CUIRect Label = Card;
		Label.x += 13.0f;
		Label.w = std::max(0.0f, Switch.x - Label.x - 6.0f);
		if(!Enabled)
			pTextRender->TextColor(MenuStyle::TextMuted);
		else if(!On)
			pTextRender->TextColor(MenuStyle::TextSecondary);
		pUi->DoLabel(&Label, pLabel, 11.5f, TEXTALIGN_ML);
		pTextRender->TextColor(pTextRender->DefaultTextColor());

		ColorRGBA TrackColor = On ? MenuStyle::Accent : ColorRGBA(0.20f, 0.25f, 0.35f, 0.95f);
		if(!Enabled)
			TrackColor.a *= 0.45f;
		Switch.Draw(TrackColor, IGraphics::CORNER_ALL, SwitchH / 2.0f);

		const float KnobSize = SwitchH - 4.0f;
		CUIRect Knob;
		Knob.w = KnobSize;
		Knob.h = KnobSize;
		Knob.x = On ? Switch.x + Switch.w - KnobSize - 2.0f : Switch.x + 2.0f;
		Knob.y = Switch.y + 2.0f;
		Knob.Draw(Enabled ? ColorRGBA(0.96f, 0.97f, 1.0f, 1.0f) : ColorRGBA(0.56f, 0.61f, 0.70f, 0.75f), IGraphics::CORNER_ALL, KnobSize / 2.0f);
	}

	void SaguasSliderRow(CUi *pUi, ITextRender *pTextRender, const void *pId, const CUIRect *pRect, const char *pLabel, int *pValue, int Min, int Max, bool Enabled)
	{
		CUIRect Card = *pRect;
		CUIRect Track;
		Track.x = Card.x + 14.0f;
		Track.w = std::max(0.0f, Card.w - 28.0f);
		Track.h = 4.0f;
		Track.y = Card.y + Card.h - 11.0f;

		constexpr float KnobDiameter = 10.0f;
		constexpr float KnobRadius = KnobDiameter / 2.0f;
		float Rel = Max > Min ? (float)(*pValue - Min) / (float)(Max - Min) : 0.0f;
		Rel = std::clamp(Rel, 0.0f, 1.0f);

		if(Enabled)
		{
			CUIRect Hit = Track;
			Hit.y -= 9.0f;
			Hit.h += 18.0f;
			const bool Inside = pUi->MouseHovered(&Hit);
			bool Grabbed = false;
			if(pUi->CheckActiveItem(pId))
			{
				if(pUi->MouseButton(0))
					Grabbed = true;
				else
					pUi->SetActiveItem(nullptr);
			}
			else if(Inside && pUi->MouseButtonClicked(0))
			{
				pUi->SetActiveItem(pId);
				Grabbed = true;
			}
			if(Inside && !pUi->MouseButton(0))
				pUi->SetHotItem(pId);

			if(Grabbed)
			{
				const float TravelMin = Track.x + KnobRadius;
				const float TravelMax = Track.x + Track.w - KnobRadius;
				const float NewRel = TravelMax > TravelMin ? std::clamp((pUi->MouseX() - TravelMin) / (TravelMax - TravelMin), 0.0f, 1.0f) : 0.0f;
				*pValue = std::clamp(Min + (int)std::lround(NewRel * (float)(Max - Min)), Min, Max);
				Rel = Max > Min ? (float)(*pValue - Min) / (float)(Max - Min) : 0.0f;
			}
		}

		const bool Hovered = Enabled && (pUi->HotItem() == pId || pUi->CheckActiveItem(pId));
		MenuStyle::PanelBorder(Card, Hovered ? ColorRGBA(0.075f, 0.10f, 0.155f, 0.97f) : MenuStyle::Surface, 6.0f);

		CUIRect LabelRow = Card;
		LabelRow.x += 12.0f;
		LabelRow.w = std::max(0.0f, LabelRow.w - 24.0f);
		LabelRow.y += 5.0f;
		LabelRow.h = 12.0f;

		if(Enabled)
			pTextRender->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.95f));
		else
			pTextRender->TextColor(MenuStyle::TextMuted);
		pUi->DoLabel(&LabelRow, pLabel, 11.0f, TEXTALIGN_ML);

		char aValue[16];
		str_format(aValue, sizeof(aValue), "%d", *pValue);
		pTextRender->TextColor(Enabled ? MenuStyle::TextSecondary : MenuStyle::TextMuted);
		pUi->DoLabel(&LabelRow, aValue, 11.0f, TEXTALIGN_MR);
		pTextRender->TextColor(pTextRender->DefaultTextColor());

		Track.Draw(ColorRGBA(0.17f, 0.22f, 0.32f, 0.9f), IGraphics::CORNER_ALL, 2.0f);
		const float KnobCenterX = Track.x + KnobRadius + (Track.w - KnobDiameter) * Rel;
		const float FillWidth = std::max(0.0f, KnobCenterX - Track.x);
		if(FillWidth > 0.0f)
		{
			CUIRect Fill = Track;
			Fill.w = FillWidth;
			ColorRGBA FillColor = MenuStyle::Accent;
			if(!Enabled)
				FillColor.a *= 0.35f;
			Fill.Draw(FillColor, IGraphics::CORNER_ALL, 2.0f);
		}

		CUIRect Knob;
		Knob.w = KnobDiameter;
		Knob.h = KnobDiameter;
		Knob.x = KnobCenterX - Knob.w / 2.0f;
		Knob.y = Track.y + Track.h / 2.0f - Knob.h / 2.0f;
		Knob.Draw(ColorRGBA(0.02f, 0.03f, 0.06f, 0.85f), IGraphics::CORNER_ALL, Knob.w / 2.0f);
		Knob.Margin(1.0f, &Knob);
		Knob.Draw(Enabled ? ColorRGBA(0.95f, 0.96f, 1.0f, 1.0f) : ColorRGBA(0.55f, 0.60f, 0.70f, 0.75f), IGraphics::CORNER_ALL, Knob.w / 2.0f);
	}

	void SaguasUrlEncode(const char *pInput, char *pOutput, size_t OutputSize)
	{
		if(pOutput == nullptr || OutputSize == 0)
			return;
		static const char s_aHex[] = "0123456789ABCDEF";
		size_t Out = 0;
		for(const unsigned char *p = (const unsigned char *)pInput; p != nullptr && *p != '\0'; p++)
		{
			const unsigned char C = *p;
			const bool Plain = std::isalnum(C) || C == '-' || C == '_' || C == '.' || C == '~';
			const size_t Needed = Plain ? 1 : 3;
			if(Out + Needed + 1 > OutputSize)
				break;
			if(Plain)
			{
				pOutput[Out++] = (char)C;
			}
			else
			{
				pOutput[Out++] = '%';
				pOutput[Out++] = s_aHex[(C >> 4) & 0xF];
				pOutput[Out++] = s_aHex[C & 0xF];
			}
		}
		pOutput[Out] = '\0';
	}

	ColorRGBA SaguasCategoryColor(const char *pName)
	{
		if(pName == nullptr || pName[0] == '\0')
			return ColorRGBA(0.78f, 0.82f, 0.90f, 1.0f);
		if(str_comp_nocase(pName, "Novice") == 0 || str_comp_nocase(pName, "Easy") == 0)
			return ColorRGBA(0.42f, 0.90f, 0.48f, 1.0f);
		if(str_comp_nocase(pName, "Moderate") == 0 || str_comp_nocase(pName, "Main") == 0)
			return ColorRGBA(0.92f, 0.88f, 0.36f, 1.0f);
		if(str_comp_nocase(pName, "Brutal") == 0 || str_comp_nocase(pName, "Hard") == 0)
			return ColorRGBA(0.97f, 0.56f, 0.24f, 1.0f);
		if(str_comp_nocase(pName, "Insane") == 0 || str_comp_nocase(pName, "Ins") == 0)
			return ColorRGBA(0.96f, 0.32f, 0.32f, 1.0f);
		if(str_comp_nocase(pName, "Extreme") == 0 || str_comp_nocase(pName, "Ext") == 0)
			return ColorRGBA(0.80f, 0.42f, 0.98f, 1.0f);
		if(str_comp_nocase(pName, "Solo") == 0 || str_comp_nocase(pName, "Sol") == 0)
			return ColorRGBA(0.45f, 0.72f, 1.0f, 1.0f);
		if(str_comp_nocase(pName, "Mod") == 0)
			return ColorRGBA(0.36f, 0.82f, 0.74f, 1.0f);
		return ColorRGBA(0.86f, 0.89f, 0.95f, 1.0f);
	}

	void SaguasFormatTime(float Time, char *pBuf, size_t BufSize)
	{
		const int Minutes = (int)(Time / 60.0f);
		const float Seconds = Time - (float)(Minutes * 60);
		if(Minutes > 0)
			str_format(pBuf, BufSize, "%02d:%05.2f", Minutes, Seconds);
		else
			str_format(pBuf, BufSize, "%05.2f", Seconds);
	}
} // namespace

void CMenus::RenderSettingsSaguas(CUIRect MainView)
{
	CUIRect Tabs;
	CUIRect HeaderRow, HeaderLeft, HeaderRight;
	MainView.HSplitTop(42.0f, &HeaderRow, &MainView);
	const float RightWidth = std::clamp(HeaderRow.w * 0.56f, 280.0f, 420.0f);
	HeaderRow.VSplitRight(RightWidth, &HeaderLeft, &HeaderRight);
	HeaderLeft.VSplitRight(8.0f, &HeaderLeft, nullptr);

	{
		CUIRect TitleLabel, SubtitleLabel;
		HeaderLeft.HSplitTop(24.0f, &TitleLabel, &HeaderLeft);
		Ui()->DoLabel(&TitleLabel, "Saguas", 20.0f, TEXTALIGN_ML);
		HeaderLeft.HSplitTop(15.0f, &SubtitleLabel, nullptr);
		TextRender()->TextColor(MenuStyle::TextSecondary);
		Ui()->DoLabel(&SubtitleLabel, Localize("Client settings"), 10.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	{
		CUIRect ControlsRow, Description, LeftPart, OpenButton;
		HeaderRight.HSplitTop(20.0f, &ControlsRow, &Description);
		ControlsRow.VSplitRight(118.0f, &LeftPart, &OpenButton);
		LeftPart.Margin(1.0f, &LeftPart);
		OpenButton.Margin(1.0f, &OpenButton);
		if(DoButton_CheckBox(&g_Config.m_SgMapStats, "Map Statistics", g_Config.m_SgMapStats, &LeftPart))
			g_Config.m_SgMapStats ^= 1;

		static CButtonContainer s_MapStatsButton;
		if(DoButton_Menu(&s_MapStatsButton, Localize("MAP STATS"), 0, &OpenButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.5f, MenuStyle::Accent))
		{
			m_MapStatsOpen = true;
			m_MapStatsSelectedMapId = -1;
			m_MapStatsListPage = 0;
			m_MapStatsHistoryPage = 0;
			GameClient()->m_SaguasMapStats.RefreshSummaries();
		}

		Description.HSplitTop(2.0f, nullptr, &Description);
		Description.HSplitTop(13.0f, &Description, nullptr);
		TextRender()->TextColor(MenuStyle::TextSecondary);
		Ui()->DoLabel(&Description, "Registra seus tempos, recordes e estatísticas em cada mapa.", 9.5f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	MainView.HSplitTop(8.0f, nullptr, &MainView);

	if(m_MapStatsOpen)
	{
		CUIRect Content = MainView;
		Content.Draw(MenuStyle::Panel, IGraphics::CORNER_ALL, 6.0f);
		Content.Margin(18.0f, &Content);
		RenderSettingsMapStats(Content);
		return;
	}

	if(g_Config.m_SgSettingsTab < 0 || g_Config.m_SgSettingsTab > 5)
		g_Config.m_SgSettingsTab = 0;

	MainView.HSplitTop(26.0f, &Tabs, &MainView);
	static CButtonContainer s_aTabButtons[6];
	static const char *s_apTabNames[6] = {"Input", "Badge", "Twitch", "KoG", "Screen", "Alerts"};
	for(int i = 0; i < 6; i++)
	{
		CUIRect Tab;
		Tabs.VSplitLeft(Tabs.w / (6 - i), &Tab, &Tabs);
		Tab.Margin(1.0f, &Tab);
		int Corner = IGraphics::CORNER_NONE;
		if(i == 0)
			Corner = IGraphics::CORNER_L;
		if(i == 5)
			Corner = IGraphics::CORNER_R;
		if(DoButton_TabAccent(&s_aTabButtons[i], Localize(s_apTabNames[i]), g_Config.m_SgSettingsTab == i, &Tab, Corner))
			g_Config.m_SgSettingsTab = i;
	}

	MainView.HSplitTop(8.0f, nullptr, &MainView);

	CUIRect Content = MainView;
	Content.Draw(MenuStyle::Panel, IGraphics::CORNER_ALL, 6.0f);
	Content.Margin(18.0f, &Content);

	if(g_Config.m_SgSettingsTab == 0)
		RenderSettingsSaguasInputs(Content);
	else if(g_Config.m_SgSettingsTab == 1)
		RenderSettingsSaguasBadge(Content);
	else if(g_Config.m_SgSettingsTab == 2)
		RenderSettingsSaguasTwitch(Content);
	else if(g_Config.m_SgSettingsTab == 3)
		RenderSettingsSaguasKog(Content);
	else if(g_Config.m_SgSettingsTab == 4)
		RenderSettingsSaguasScreen(Content);
	else
		RenderSettingsSaguasAlerts(Content);
}

void CMenus::RenderSettingsSaguasScreen(CUIRect MainView)
{
	CUIRect Row, Off, On;

	MenuStyle::SectionHeader(Ui(), TextRender(), &MainView, Localize("Screen ratio"), Localize("Applies to the game. HUD and menus stay normal."));
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Activation"));

	MainView.HSplitTop(26.0f, &Row, &MainView);
	Row.VSplitLeft(Row.w / 2.0f, &Off, &On);
	Off.Margin(1.0f, &Off);
	On.Margin(1.0f, &On);
	static CButtonContainer s_OffButton;
	static CButtonContainer s_OnButton;
	if(DoButton_TabAccent(&s_OffButton, Localize("Off"), g_Config.m_SgScreenRatioMode == 0, &Off, IGraphics::CORNER_L))
		g_Config.m_SgScreenRatioMode = 0;
	if(DoButton_TabAccent(&s_OnButton, Localize("On"), g_Config.m_SgScreenRatioMode != 0, &On, IGraphics::CORNER_R))
		g_Config.m_SgScreenRatioMode = 1;

	MainView.HSplitTop(12.0f, nullptr, &MainView);
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Ratio"));

	MainView.HSplitTop(24.0f, &Row, &MainView);
	Ui()->DoScrollbarOption(&g_Config.m_SgScreenRatio, &g_Config.m_SgScreenRatio, &Row, Localize("Horizontal scale"), 50, 200, &CUi::ms_LinearScrollbarScale, 0u, "%");

	MainView.HSplitTop(8.0f, nullptr, &MainView);
	MainView.HSplitTop(24.0f, &Row, &MainView);
	static CButtonContainer s_aPresetButtons[4];
	static const int s_aPresetValues[4] = {75, 90, 100, 133};
	static const char *s_apPresetNames[4] = {"4:3", "16:10", "16:9", "21:9"};
	for(int i = 0; i < 4; i++)
	{
		CUIRect Preset;
		Row.VSplitLeft(Row.w / (4 - i), &Preset, &Row);
		Preset.Margin(1.0f, &Preset);
		int Corner = IGraphics::CORNER_NONE;
		if(i == 0)
			Corner = IGraphics::CORNER_L;
		if(i == 3)
			Corner = IGraphics::CORNER_R;
		if(DoButton_TabAccent(&s_aPresetButtons[i], s_apPresetNames[i], g_Config.m_SgScreenRatio == s_aPresetValues[i], &Preset, Corner))
		{
			g_Config.m_SgScreenRatio = s_aPresetValues[i];
			g_Config.m_SgScreenRatioMode = 1;
		}
	}
}

void CMenus::RenderSettingsSaguasAlerts(CUIRect MainView)
{
	CUIRect Card, Row;

	MenuStyle::SectionHeader(Ui(), TextRender(), &MainView, Localize("Background Alerts"), Localize("Notifications when the game is in the background."));

	// Event alerts
	MainView.HSplitTop(4.0f, nullptr, &MainView);
	MainView.HSplitTop(62.0f, &Card, &MainView);
	MenuStyle::PanelBorder(Card, MenuStyle::Surface);
	Card.Margin(8.0f, &Card);
	Card.HSplitTop(20.0f, &Row, &Card);
	if(DoButton_CheckBox(&g_Config.m_SgAlertUnfreeze, Localize("Notify when unfreezing (background)"), g_Config.m_SgAlertUnfreeze, &Row))
		g_Config.m_SgAlertUnfreeze ^= 1;
	Card.HSplitTop(4.0f, nullptr, &Card);
	Card.HSplitTop(20.0f, &Row, &Card);
	if(DoButton_CheckBox(&g_Config.m_SgAlertMoved, Localize("Notify when moved or the block changes (background)"), g_Config.m_SgAlertMoved, &Row))
		g_Config.m_SgAlertMoved ^= 1;

	// Alert methods
	MainView.HSplitTop(10.0f, nullptr, &MainView);
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Alert methods (independent):"));
	MainView.HSplitTop(4.0f, nullptr, &MainView);
	MainView.HSplitTop(86.0f, &Card, &MainView);
	MenuStyle::PanelBorder(Card, MenuStyle::Surface);
	Card.Margin(8.0f, &Card);
	Card.HSplitTop(20.0f, &Row, &Card);
	if(DoButton_CheckBox(&g_Config.m_SgAlertSound, Localize("Sound alert"), g_Config.m_SgAlertSound, &Row))
		g_Config.m_SgAlertSound ^= 1;
	Card.HSplitTop(4.0f, nullptr, &Card);
	Card.HSplitTop(20.0f, &Row, &Card);
	if(DoButton_CheckBox(&g_Config.m_SgAlertFlash, Localize("Flash taskbar"), g_Config.m_SgAlertFlash, &Row))
		g_Config.m_SgAlertFlash ^= 1;
	Card.HSplitTop(4.0f, nullptr, &Card);
	Card.HSplitTop(20.0f, &Row, &Card);
	if(DoButton_CheckBox(&g_Config.m_SgAlertDesktop, Localize("Desktop notification"), g_Config.m_SgAlertDesktop, &Row))
		g_Config.m_SgAlertDesktop ^= 1;

	// AFK auto-reply and return notice
	MainView.HSplitTop(10.0f, nullptr, &MainView);
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("AFK and return"));
	MainView.HSplitTop(4.0f, nullptr, &MainView);
	MainView.HSplitTop(24.0f, &Row, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SgAfkAutoReply, Localize("Auto-responder when tagged while tabbed out (AFK)"), g_Config.m_SgAfkAutoReply, &Row))
		g_Config.m_SgAfkAutoReply ^= 1;

	if(g_Config.m_SgAfkAutoReply)
	{
		MainView.HSplitTop(4.0f, nullptr, &MainView);
		CUIRect MessageRow, LabelCol, InputCol;
		MainView.HSplitTop(22.0f, &MessageRow, &MainView);
		MessageRow.VSplitLeft(190.0f, &LabelCol, &InputCol);
		LabelCol.VSplitRight(8.0f, &LabelCol, nullptr);
		TextRender()->TextColor(MenuStyle::TextSecondary);
		Ui()->DoLabel(&LabelCol, Localize("AFK message"), 10.5f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		static CLineInput s_AfkMsgInput;
		s_AfkMsgInput.SetBuffer(g_Config.m_SgAfkAutoReplyMsg, sizeof(g_Config.m_SgAfkAutoReplyMsg));
		s_AfkMsgInput.SetEmptyText(Localize("AFK message"));
		Ui()->DoEditBox(&s_AfkMsgInput, &InputCol, 12.0f, IGraphics::CORNER_ALL);

		MainView.HSplitTop(6.0f, nullptr, &MainView);
		MainView.HSplitTop(22.0f, &Row, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgAfkAutoReplyCooldown, &g_Config.m_SgAfkAutoReplyCooldown, &Row, Localize("Cooldown per player"), 5, 120, &CUi::ms_LinearScrollbarScale, 0u, "s");
	}

	MainView.HSplitTop(6.0f, nullptr, &MainView);
	MainView.HSplitTop(20.0f, &Row, &MainView);
	if(DoButton_CheckBox(&g_Config.m_SgAfkNotifyOnReturn, Localize("Notify in chat when returning if someone tagged you"), g_Config.m_SgAfkNotifyOnReturn, &Row))
		g_Config.m_SgAfkNotifyOnReturn ^= 1;
}

void CMenus::RenderSettingsSaguasInputs(CUIRect MainView)
{
	CUIRect Row, Button;
	static CButtonContainer s_aModeButtons[SG_INPUTS_LENGTH];
	static const char *s_apModeNames[SG_INPUTS_LENGTH] = {
		"Off", "Fast", "Best", "Saiko", "Delta",
		"F", "Cloud", "Meow", "Snow", "Next"};

	MenuStyle::SectionHeader(Ui(), TextRender(), &MainView, Localize("Input prediction"), Localize("Higher values feel more responsive."));
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Mode"));

	for(int RowIndex = 0; RowIndex < 2; RowIndex++)
	{
		MainView.HSplitTop(RowIndex == 0 ? 0.0f : 4.0f, nullptr, &MainView);
		MainView.HSplitTop(24.0f, &Row, &MainView);
		for(int Col = 0; Col < 5; Col++)
		{
			CUIRect ModeButton;
			Row.VSplitLeft(Row.w / (5 - Col), &ModeButton, &Row);
			ModeButton.Margin(1.0f, &ModeButton);
			const int Mode = RowIndex * 5 + Col;
			int Corner = IGraphics::CORNER_NONE;
			if(Col == 0)
				Corner = IGraphics::CORNER_L;
			if(Col == 4)
				Corner = IGraphics::CORNER_R;
			if(DoButton_TabAccent(&s_aModeButtons[Mode], s_apModeNames[Mode], g_Config.m_SgInputs == Mode, &ModeButton, Corner))
			{
				g_Config.m_SgInputs = Mode;
				DefaultModeAmount(Mode);
			}
		}
	}

	int *pAmount = ModeAmount(g_Config.m_SgInputs);
	int *pOthers = ModeOthers(g_Config.m_SgInputs);

	MainView.HSplitTop(12.0f, nullptr, &MainView);
	if(pAmount != nullptr)
		MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Adjustments"));

	if(g_Config.m_SgInputs == SG_INPUTS_FAST)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgFastInputAmount, &g_Config.m_SgFastInputAmount, &Button, Localize("Prediction offset (ms)"), 0, 100);
	}
	else if(g_Config.m_SgInputs == SG_INPUTS_BEST)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgBestInputAmount, &g_Config.m_SgBestInputAmount, &Button, Localize("Prediction offset (0.01 ticks)"), 0, 1000);

		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgBestInputSmoothing, &g_Config.m_SgBestInputSmoothing, &Button, Localize("Smoothing"), 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");

		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgBestInputLatencyComp, &g_Config.m_SgBestInputLatencyComp, &Button, Localize("Latency compensation"), 0, 50, &CUi::ms_LinearScrollbarScale, 0u, "%");

		MainView.HSplitTop(20.0f, &Row, &MainView);
		Row.VSplitLeft(Row.w * 0.5f, &Button, &Row);
		Ui()->DoLabel(&Button, Localize("Interpolation"), 13.0f, TEXTALIGN_ML);
		static CButtonContainer s_aInterpolationButtons[3];
		static const char *s_apInterpolationNames[3] = {"Linear", "Cubic", "Smooth"};
		for(int i = 0; i < 3; i++)
		{
			CUIRect InterpolationButton;
			Row.VSplitLeft(Row.w / (3 - i), &InterpolationButton, &Row);
			InterpolationButton.Margin(1.0f, &InterpolationButton);
			int Corner = IGraphics::CORNER_NONE;
			if(i == 0)
				Corner = IGraphics::CORNER_L;
			if(i == 2)
				Corner = IGraphics::CORNER_R;
			if(DoButton_TabAccent(&s_aInterpolationButtons[i], Localize(s_apInterpolationNames[i]), g_Config.m_SgBestInputInterpolation == i + 1, &InterpolationButton, Corner))
				g_Config.m_SgBestInputInterpolation = i + 1;
		}
	}
	else if(g_Config.m_SgInputs == SG_INPUTS_SAIKO)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgSaikoInputAmount, &g_Config.m_SgSaikoInputAmount, &Button, Localize("Prediction offset (0.01 ticks)"), 0, 500);
	}
	else if(g_Config.m_SgInputs == SG_INPUTS_DELTA)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgDeltaInputAmount, &g_Config.m_SgDeltaInputAmount, &Button, Localize("Prediction offset (0.01 ticks)"), 0, 500);
	}
	else if(g_Config.m_SgInputs == SG_INPUTS_F)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgFInputAmount, &g_Config.m_SgFInputAmount, &Button, Localize("Prediction offset (0.001 ticks)"), 0, 5000);
	}
	else if(g_Config.m_SgInputs == SG_INPUTS_CLOUD)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgCloudInputAmount, &g_Config.m_SgCloudInputAmount, &Button, Localize("Prediction offset (0.01 ticks)"), 0, 500);
	}
	else if(g_Config.m_SgInputs == SG_INPUTS_MEOW)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgMeowInputAmount, &g_Config.m_SgMeowInputAmount, &Button, Localize("Prediction offset (0.000001 ticks)"), 0, 5000000);
	}
	else if(g_Config.m_SgInputs == SG_INPUTS_SNOW)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgSnowInputAmount, &g_Config.m_SgSnowInputAmount, &Button, Localize("Prediction offset (0.01 ticks)"), 0, 500);

		MainView.HSplitTop(20.0f, &Button, &MainView);
		if(DoButton_CheckBox(&g_Config.m_SgSnowInputHookAmountEnabled, Localize("Separate hook amount"), g_Config.m_SgSnowInputHookAmountEnabled, &Button))
			g_Config.m_SgSnowInputHookAmountEnabled ^= 1;

		if(g_Config.m_SgSnowInputHookAmountEnabled)
		{
			MainView.HSplitTop(20.0f, &Button, &MainView);
			Ui()->DoScrollbarOption(&g_Config.m_SgSnowInputHookAmount, &g_Config.m_SgSnowInputHookAmount, &Button, Localize("Hook amount"), 1, 100, &CUi::ms_LinearScrollbarScale, 0u, "ms");
		}
	}
	else if(g_Config.m_SgInputs == SG_INPUTS_NEXT)
	{
		MainView.HSplitTop(20.0f, &Button, &MainView);
		Ui()->DoScrollbarOption(&g_Config.m_SgNextInputAmount, &g_Config.m_SgNextInputAmount, &Button, Localize("Prediction offset (0.01 ticks)"), 0, 500);
	}

	if(pAmount && pOthers)
	{
		MainView.HSplitTop(8.0f, nullptr, &MainView);
		MainView.HSplitTop(20.0f, &Button, &MainView);
		if(DoButton_CheckBox(pOthers, Localize("Predict other tees"), *pOthers, &Button))
			*pOthers ^= 1;
	}

	MainView.HSplitTop(14.0f, nullptr, &MainView);
	MainView.HSplitTop(18.0f, &Button, &MainView);
	TextRender()->TextColor(MenuStyle::TextMuted);
	Ui()->DoLabel(&Button, Localize("Re-predicting on key press removes the input delay."), 11.0f, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
}

void CMenus::RenderSettingsSaguasBadge(CUIRect MainView)
{
	CUIRect PreviewCard, Row, LeftCell, RightCell;

	MenuStyle::SectionHeader(Ui(), TextRender(), &MainView, Localize("Client badge"), Localize("Badge shown for players using this client."));

	MainView.HSplitTop(92.0f, &PreviewCard, &MainView);
	MenuStyle::PanelBorder(PreviewCard, ColorRGBA(0.045f, 0.06f, 0.10f, 0.94f), 6.0f);

	MainView.HSplitTop(8.0f, nullptr, &MainView);
	MainView.HSplitTop(30.0f, &Row, &MainView);
	Row.VSplitMid(&LeftCell, &RightCell, 10.0f);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeScoreboard, &LeftCell, Localize("Show badges in the scoreboard"), &g_Config.m_ClSaguasBadgeScoreboard, true);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplate, &RightCell, Localize("Show badges in name plates"), &g_Config.m_ClSaguasBadgeNameplate, true);

	MainView.HSplitTop(6.0f, nullptr, &MainView);
	MainView.HSplitTop(30.0f, &Row, &MainView);
	Row.VSplitMid(&LeftCell, &RightCell, 10.0f);
	const bool NamePlateBadgeOn = g_Config.m_ClSaguasBadge && g_Config.m_ClSaguasBadgeNameplate;
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeAboveSelf, &LeftCell, Localize("Show your badge above yourself"), &g_Config.m_ClSaguasBadgeAboveSelf, NamePlateBadgeOn);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplateDynamic, &RightCell, Localize("Dynamic badge position"), &g_Config.m_ClSaguasBadgeNameplateDynamic, NamePlateBadgeOn);

	MainView.HSplitTop(6.0f, nullptr, &MainView);
	MainView.HSplitTop(30.0f, &Row, &MainView);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgPresence, &Row, Localize("Show Saguas users per server in the server browser"), &g_Config.m_SgPresence, true);

	MainView.HSplitTop(8.0f, nullptr, &MainView);
	MainView.HSplitTop(36.0f, &Row, &MainView);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeScoreboardSize, &Row, Localize("Scoreboard badge size"), &g_Config.m_ClSaguasBadgeScoreboardSize, -50, 100, g_Config.m_ClSaguasBadgeScoreboard != 0);
	MainView.HSplitTop(5.0f, nullptr, &MainView);
	MainView.HSplitTop(36.0f, &Row, &MainView);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplateSize, &Row, Localize("Name plate badge size"), &g_Config.m_ClSaguasBadgeNameplateSize, -50, 100, NamePlateBadgeOn);
	MainView.HSplitTop(5.0f, nullptr, &MainView);
	MainView.HSplitTop(36.0f, &Row, &MainView);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplateOffsetX, &Row, Localize("Horizontal badge offset"), &g_Config.m_ClSaguasBadgeNameplateOffsetX, -400, 400, NamePlateBadgeOn);
	MainView.HSplitTop(5.0f, nullptr, &MainView);
	MainView.HSplitTop(36.0f, &Row, &MainView);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplateOffsetY, &Row, Localize("Vertical badge offset"), &g_Config.m_ClSaguasBadgeNameplateOffsetY, -400, 400, NamePlateBadgeOn);

	GameClient()->m_NamePlates.RenderNamePlatePreview(vec2(PreviewCard.x + PreviewCard.w / 2.0f, PreviewCard.y + PreviewCard.h / 2.0f - 16.0f), 0, true);
}

void CMenus::RenderSettingsSaguasTwitch(CUIRect MainView)
{
	CUIRect Card, Row;
	const float Rounding = 5.0f;

	MenuStyle::SectionHeader(Ui(), TextRender(), &MainView, Localize("Twitch"));

	CSaguasTwitch &Twitch = GameClient()->m_SaguasTwitch;

	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Connection"));
	MainView.HSplitTop(60.0f, &Card, &MainView);
	MenuStyle::PanelBorder(Card, MenuStyle::Surface);
	Card.Margin(12.0f, &Card);

	CUIRect Avatar, Status, Action;
	Card.VSplitLeft(36.0f, &Avatar, &Card);
	Card.VSplitLeft(8.0f, nullptr, &Card);
	Card.VSplitLeft(Card.w - 116.0f, &Status, &Card);
	Card.VSplitLeft(8.0f, nullptr, &Card);
	Card.VSplitLeft(108.0f, &Action, &Card);

	Avatar.Draw(ColorRGBA(0.36f, 0.17f, 0.64f, 0.9f), IGraphics::CORNER_ALL, 6.0f);
	if(Twitch.HasAvatar())
	{
		Graphics()->TextureSet(Twitch.AvatarTexture());
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
		IGraphics::CQuadItem AvatarQuad(Avatar.x + 2.0f, Avatar.y + 2.0f, Avatar.w - 4.0f, Avatar.h - 4.0f);
		Graphics()->QuadsDrawTL(&AvatarQuad, 1);
		Graphics()->QuadsEnd();
		Graphics()->TextureClear();
	}
	else
	{
		Ui()->DoLabel(&Avatar, "T", 20.0f, TEXTALIGN_MC);
	}

	Ui()->DoLabel(&Status, Twitch.StatusText(), 13.0f, TEXTALIGN_ML);

	const bool TwitchBusy = Twitch.IsBusy();
	const bool TwitchFieldMatches = Twitch.MatchesChannel(g_Config.m_SgTwitchChannel);
	static CButtonContainer s_TwitchButton;
	const char *pTwitchButton = TwitchBusy && TwitchFieldMatches ? Localize("Disconnect") : Localize("Connect");
	if(DoButton_Menu(&s_TwitchButton, pTwitchButton, 0, &Action, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.36f, 0.17f, 0.64f, 0.9f)))
	{
		if(TwitchBusy && TwitchFieldMatches)
		{
			Twitch.Disconnect();
		}
		else if(Twitch.Connect(g_Config.m_SgTwitchChannel))
		{
			str_copy(g_Config.m_SgTwitchChannel, Twitch.Channel(), sizeof(g_Config.m_SgTwitchChannel));
		}
	}

	MainView.HSplitTop(12.0f, nullptr, &MainView);
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Channel"));

	static CLineInput s_TwitchChannelInput;
	s_TwitchChannelInput.SetBuffer(g_Config.m_SgTwitchChannel, sizeof(g_Config.m_SgTwitchChannel));
	s_TwitchChannelInput.SetEmptyText(Localize("channel name or URL"));
	MainView.HSplitTop(22.0f, &Row, &MainView);
	const bool TwitchInputWasActive = CLineInput::GetActiveInput() == &s_TwitchChannelInput;
	Ui()->DoEditBox(&s_TwitchChannelInput, &Row, 13.0f, IGraphics::CORNER_ALL);
	const bool TwitchInputActive = CLineInput::GetActiveInput() == &s_TwitchChannelInput;
	if(TwitchInputWasActive && !TwitchInputActive && !Twitch.MatchesChannel(g_Config.m_SgTwitchChannel) && Twitch.IsValidChannel(g_Config.m_SgTwitchChannel))
	{
		if(Twitch.Connect(g_Config.m_SgTwitchChannel))
			str_copy(g_Config.m_SgTwitchChannel, Twitch.Channel(), sizeof(g_Config.m_SgTwitchChannel));
	}

	MainView.HSplitTop(12.0f, nullptr, &MainView);
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Notifications"));
	MainView.HSplitTop(20.0f, &Row, &MainView);
	CUIRect SoundCheck, Volume, Test;
	Row.VSplitLeft(150.0f, &SoundCheck, &Row);
	if(DoButton_CheckBox(&g_Config.m_SgTwitchSound, Localize("Notification sound"), g_Config.m_SgTwitchSound, &SoundCheck))
		g_Config.m_SgTwitchSound ^= 1;
	Row.VSplitLeft(8.0f, nullptr, &Row);
	Row.VSplitLeft(Row.w - 72.0f, &Volume, &Row);
	Ui()->DoScrollbarOption(&g_Config.m_SgTwitchSoundVolume, &g_Config.m_SgTwitchSoundVolume, &Volume, Localize("Volume"), 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
	Row.VSplitLeft(8.0f, nullptr, &Row);
	Row.VSplitLeft(64.0f, &Test, &Row);
	static CButtonContainer s_TestSoundButton;
	if(DoButton_Menu(&s_TestSoundButton, Localize("Test"), 0, &Test, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, MenuStyle::SurfaceElevated))
		Twitch.PlayTestSound();
}

void CMenus::RenderSettingsSaguasKog(CUIRect MainView)
{
	CSaguasKog &Kog = GameClient()->m_SaguasKog;
	const float Rounding = 4.0f;

	const bool TeamMode = g_Config.m_SgKogViewMode == 1;
	const bool IsKog = g_Config.m_SgKogSource == 1;
	const CSaguasKog::ESource Source = IsKog ? CSaguasKog::ESource::KOG : CSaguasKog::ESource::DDNET;
	const ColorRGBA PanelFill(0.045f, 0.06f, 0.10f, 0.94f);
	const ColorRGBA RowFill(0.0f, 0.0f, 0.0f, 0.28f);
	const ColorRGBA HeaderBand(0.0f, 0.0f, 0.0f, 0.30f);

	// ---------- Row 1: mode, source, reload and web links ----------
	CUIRect Toolbar, LeftGroup, RightGroup, Button;
	MainView.HSplitTop(24.0f, &Toolbar, &MainView);
	Toolbar.VSplitRight(152.0f, &LeftGroup, &RightGroup);

	static CButtonContainer s_aModeButtons[2];
	static CButtonContainer s_aSourceButtons[2];
	static CButtonContainer s_RefreshButton;
	static CButtonContainer s_DDNetWebButton;
	static CButtonContainer s_KoGWebButton;

	LeftGroup.VSplitLeft(84.0f, &Button, &LeftGroup);
	Button.Margin(1.0f, &Button);
	if(DoButton_Menu(&s_aModeButtons[0], Localize("Individual"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L, Rounding, 0.22f, TeamMode ? MenuStyle::SurfaceElevated : MenuStyle::Accent))
	{
		if(TeamMode)
			g_Config.m_SgKogViewMode = 0;
	}
	LeftGroup.VSplitLeft(64.0f, &Button, &LeftGroup);
	Button.Margin(1.0f, &Button);
	if(DoButton_Menu(&s_aModeButtons[1], Localize("Team"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R, Rounding, 0.22f, TeamMode ? MenuStyle::Accent : MenuStyle::SurfaceElevated))
	{
		if(!TeamMode)
		{
			g_Config.m_SgKogViewMode = 1;
			Kog.TeamMarkDirty();
		}
	}

	LeftGroup.VSplitLeft(10.0f, nullptr, &LeftGroup);

	LeftGroup.VSplitLeft(60.0f, &Button, &LeftGroup);
	Button.Margin(1.0f, &Button);
	if(DoButton_Menu(&s_aSourceButtons[0], "DDNet", 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L, Rounding, 0.22f, IsKog ? MenuStyle::SurfaceElevated : MenuStyle::Accent))
	{
		if(IsKog)
		{
			g_Config.m_SgKogSource = 0;
			Kog.OnSourceChanged();
		}
	}
	LeftGroup.VSplitLeft(46.0f, &Button, &LeftGroup);
	Button.Margin(1.0f, &Button);
	if(DoButton_Menu(&s_aSourceButtons[1], "KoG", 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R, Rounding, 0.22f, IsKog ? MenuStyle::Accent : MenuStyle::SurfaceElevated))
	{
		if(!IsKog)
		{
			g_Config.m_SgKogSource = 1;
			Kog.OnSourceChanged();
		}
	}

	LeftGroup.VSplitLeft(10.0f, nullptr, &LeftGroup);
	LeftGroup.VSplitLeft(88.0f, &Button, &LeftGroup);
	if(DoButton_Menu(&s_RefreshButton, Localize("Reload"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, ColorRGBA(0.09f, 0.25f, 0.32f, 0.95f)))
		Kog.Refresh();

	const char *pWebName = Kog.Profile().m_Valid ? Kog.Profile().m_aName : (g_Config.m_SgKogPlayer[0] != '\0' ? g_Config.m_SgKogPlayer : Client()->PlayerName());

	RightGroup.VSplitRight(66.0f, &RightGroup, &Button);
	if(DoButton_Menu(&s_KoGWebButton, "KoG.tw", 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, ColorRGBA(0.38f, 0.22f, 0.10f, 0.95f)))
	{
		char aEscaped[256];
		SaguasUrlEncode(pWebName, aEscaped, sizeof(aEscaped));
		char aUrl[512];
		str_format(aUrl, sizeof(aUrl), "https://kog.tw/#p=players&player=%s", aEscaped);
		Client()->ViewLink(aUrl);
	}
	RightGroup.VSplitRight(4.0f, &RightGroup, nullptr);
	RightGroup.VSplitRight(78.0f, &RightGroup, &Button);
	if(DoButton_Menu(&s_DDNetWebButton, "DDNet.org", 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, ColorRGBA(0.10f, 0.23f, 0.45f, 0.95f)))
	{
		char aEscaped[256];
		SaguasUrlEncode(pWebName, aEscaped, sizeof(aEscaped));
		char aUrl[512];
		str_format(aUrl, sizeof(aUrl), "https://ddnet.org/players/%s", aEscaped);
		Client()->ViewLink(aUrl);
	}

	// ---------- Row 2: search or team controls ----------
	MainView.HSplitTop(4.0f, nullptr, &MainView);

	static CLineInput s_KogPlayerInput;
	static CLineInput s_KogTeamInput;
	static char s_aTeamInputBuf[64] = "";
	static CButtonContainer s_SearchButton;
	static CButtonContainer s_MyProfileButton;
	static CButtonContainer s_DetectTeamButton;
	static CButtonContainer s_AddTeamButton;
	static CButtonContainer s_ClearTeamButton;

	CUIRect Row2;
	MainView.HSplitTop(24.0f, &Row2, &MainView);

	if(!TeamMode)
	{
		CUIRect Input, ButtonArea;
		Row2.VSplitLeft(250.0f, &Input, &Row2);
		s_KogPlayerInput.SetBuffer(g_Config.m_SgKogPlayer, sizeof(g_Config.m_SgKogPlayer));
		s_KogPlayerInput.SetEmptyText(Localize("player name"));
		const bool InputWasActive = CLineInput::GetActiveInput() == &s_KogPlayerInput;
		Ui()->DoEditBox(&s_KogPlayerInput, &Input, 12.0f, IGraphics::CORNER_ALL);
		const bool EnterPressed = InputWasActive && Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER);

		Row2.VSplitLeft(6.0f, nullptr, &Row2);
		Row2.VSplitLeft(76.0f, &ButtonArea, &Row2);
		bool SearchPressed = DoButton_Menu(&s_SearchButton, Localize("Search"), 0, &ButtonArea, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, MenuStyle::Accent);
		Row2.VSplitLeft(6.0f, nullptr, &Row2);
		Row2.VSplitLeft(88.0f, &ButtonArea, &Row2);
		if(DoButton_Menu(&s_MyProfileButton, Localize("My profile"), 0, &ButtonArea, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, ColorRGBA(0.12f, 0.36f, 0.27f, 0.95f)))
		{
			str_copy(g_Config.m_SgKogPlayer, Client()->PlayerName(), sizeof(g_Config.m_SgKogPlayer));
			SearchPressed = true;
		}
		if(SearchPressed || EnterPressed)
		{
			Kog.Search(g_Config.m_SgKogPlayer);
			if(EnterPressed)
				Ui()->SetActiveItem(nullptr);
		}

		Row2.VSplitLeft(10.0f, nullptr, &Row2);
		const CSaguasKog::EStatus Status = Kog.Status();
		if(Status == CSaguasKog::EStatus::LOADING)
		{
			TextRender()->TextColor(MenuStyle::TextSecondary);
			Ui()->DoLabel(&Row2, Kog.StatusText(), 10.5f, TEXTALIGN_MR);
		}
		else if(Status == CSaguasKog::EStatus::NOT_FOUND || Status == CSaguasKog::EStatus::ERROR || Status == CSaguasKog::EStatus::EMPTY)
		{
			TextRender()->TextColor(MenuStyle::Danger);
			Ui()->DoLabel(&Row2, Kog.StatusText(), 10.5f, TEXTALIGN_MR);
		}
		else if(Status == CSaguasKog::EStatus::DONE)
		{
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&Row2, IsKog ? Localize("Data from kog.tw") : Localize("Data from ddnet.org"), 10.5f, TEXTALIGN_MR);
		}
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	else
	{
		CUIRect Input, ButtonArea;
		Row2.VSplitLeft(98.0f, &ButtonArea, &Row2);
		if(DoButton_Menu(&s_DetectTeamButton, Localize("Detect team"), 0, &ButtonArea, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, ColorRGBA(0.12f, 0.36f, 0.27f, 0.95f)))
			Kog.TeamDetect();
		Row2.VSplitLeft(6.0f, nullptr, &Row2);
		Row2.VSplitLeft(190.0f, &Input, &Row2);
		s_KogTeamInput.SetBuffer(s_aTeamInputBuf, sizeof(s_aTeamInputBuf));
		s_KogTeamInput.SetEmptyText(Localize("Add player..."));
		const bool TeamInputWasActive = CLineInput::GetActiveInput() == &s_KogTeamInput;
		Ui()->DoEditBox(&s_KogTeamInput, &Input, 12.0f, IGraphics::CORNER_ALL);
		const bool TeamEnterPressed = TeamInputWasActive && Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER);

		Row2.VSplitLeft(6.0f, nullptr, &Row2);
		Row2.VSplitLeft(74.0f, &ButtonArea, &Row2);
		if(DoButton_Menu(&s_AddTeamButton, Localize("Add"), 0, &ButtonArea, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, MenuStyle::Accent) || TeamEnterPressed)
		{
			Kog.TeamAdd(s_aTeamInputBuf);
			s_aTeamInputBuf[0] = '\0';
			if(TeamEnterPressed)
				Ui()->SetActiveItem(nullptr);
		}
		Row2.VSplitLeft(6.0f, nullptr, &Row2);
		Row2.VSplitLeft(68.0f, &ButtonArea, &Row2);
		if(DoButton_Menu(&s_ClearTeamButton, Localize("Clear"), 0, &ButtonArea, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, ColorRGBA(0.40f, 0.16f, 0.18f, 0.95f)))
			Kog.TeamClear();

		Row2.VSplitLeft(10.0f, nullptr, &Row2);
		TextRender()->TextColor(MenuStyle::TextSecondary);
		Ui()->DoLabel(&Row2, Kog.TeamStatusText(), 10.5f, TEXTALIGN_MR);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	// ---------- Team comparison view ----------
	if(TeamMode)
	{
		MainView.HSplitTop(5.0f, nullptr, &MainView);
		CUIRect TeamLeft, TeamRight;
		MainView.VSplitLeft(286.0f, &TeamLeft, &MainView);
		MainView.VSplitLeft(6.0f, nullptr, &MainView);
		TeamRight = MainView;

		MenuStyle::PanelBorder(TeamLeft, PanelFill, 6.0f);
		MenuStyle::PanelBorder(TeamRight, PanelFill, 6.0f);
		TeamLeft.Margin(3.0f, &TeamLeft);
		TeamRight.Margin(3.0f, &TeamRight);

		// Left: team members
		CUIRect MembersHeader, MembersList;
		TeamLeft.HSplitTop(20.0f, &MembersHeader, &MembersList);
		MembersList.HSplitTop(2.0f, nullptr, &MembersList);
		MembersHeader.Draw(HeaderBand, IGraphics::CORNER_ALL, 3.0f);
		char aMembersTitle[64];
		str_format(aMembersTitle, sizeof(aMembersTitle), "%s (%d)", Localize("Team members"), Kog.NumTeamPlayers());
		TextRender()->TextColor(MenuStyle::Warning);
		Ui()->DoLabel(&MembersHeader, aMembersTitle, 11.0f, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		static CScrollRegion s_KogMembersScroll;
		CScrollRegionParams MemParams;
		MemParams.m_ScrollUnit = 24.0f;
		MemParams.m_ScrollbarMargin = 2.0f;
		s_KogMembersScroll.Begin(&MembersList, &MemParams);
		{
			static CButtonContainer s_aMemberRemoveButtons[12];
			int RemoveIndex = -1;
			if(Kog.NumTeamPlayers() == 0)
			{
				CUIRect EmptyLabel;
				MembersList.HSplitTop(46.0f, &EmptyLabel, &MembersList);
				if(s_KogMembersScroll.AddRect(EmptyLabel))
				{
					TextRender()->TextColor(MenuStyle::TextMuted);
					Ui()->DoLabel(&EmptyLabel, Localize("No players in the team. Use Detect team or add names above."), 10.0f, TEXTALIGN_MC);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
			}
			else
			{
				const float RowH = 22.0f;
				for(int i = 0; i < Kog.NumTeamPlayers(); i++)
				{
					CUIRect ItemRect;
					MembersList.HSplitTop(RowH, &ItemRect, &MembersList);
					MembersList.HSplitTop(2.0f, nullptr, &MembersList);
					if(!s_KogMembersScroll.AddRect(ItemRect))
						continue;
					ItemRect.Draw(RowFill, IGraphics::CORNER_ALL, 3.0f);
					ItemRect.Margin(3.0f, &ItemRect);

					CUIRect RemoveBtn, StatCol, NameCol = ItemRect;
					NameCol.VSplitRight(18.0f, &NameCol, &RemoveBtn);
					NameCol.VSplitRight(6.0f, &NameCol, nullptr);
					NameCol.VSplitRight(108.0f, &NameCol, &StatCol);

					SLabelProperties NameProps;
					NameProps.m_MaxWidth = NameCol.w;
					NameProps.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&NameCol, Kog.TeamPlayer(i), 10.5f, TEXTALIGN_ML, NameProps);

					const CSaguasKog::SProfile *pMember = Kog.CachedProfile(Source, Kog.TeamPlayer(i));
					if(pMember != nullptr)
					{
						char aStat[64];
						if(!IsKog && pMember->m_Rank > 0)
							str_format(aStat, sizeof(aStat), "%d pts (#%d)", pMember->m_Points, pMember->m_Rank);
						else
							str_format(aStat, sizeof(aStat), "%d pts", pMember->m_Points);
						TextRender()->TextColor(MenuStyle::Success);
						Ui()->DoLabel(&StatCol, aStat, 10.0f, TEXTALIGN_MR);
					}
					else
					{
						TextRender()->TextColor(MenuStyle::Warning);
						Ui()->DoLabel(&StatCol, Localize("Loading..."), 9.5f, TEXTALIGN_MR);
					}
					TextRender()->TextColor(TextRender()->DefaultTextColor());

					if(DoButton_Menu(&s_aMemberRemoveButtons[i], "X", 0, &RemoveBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 3.0f, 0.0f, ColorRGBA(0.40f, 0.16f, 0.18f, 0.95f)))
						RemoveIndex = i;
				}
			}
			if(RemoveIndex >= 0)
				Kog.TeamRemove(RemoveIndex);
		}
		s_KogMembersScroll.End();

		// Right: common unfinished maps
		CUIRect CommonHeader, CommonList;
		TeamRight.HSplitTop(20.0f, &CommonHeader, &CommonList);
		CommonList.HSplitTop(2.0f, nullptr, &CommonList);
		CommonHeader.Draw(HeaderBand, IGraphics::CORNER_ALL, 3.0f);

		static int s_KogSortMode = 0; // 0 = A-Z, 1 = points high, 2 = points low
		static CButtonContainer s_KogSortButton;
		static CLineInput s_KogMapFilter;
		static char s_aMapFilterBuf[48] = "";
		CUIRect SortBtn, FilterBox, TitleRect = CommonHeader;
		TitleRect.VSplitRight(96.0f, &TitleRect, &SortBtn);
		SortBtn.Margin(1.0f, &SortBtn);
		TitleRect.VSplitRight(128.0f, &TitleRect, &FilterBox);
		FilterBox.Margin(1.0f, &FilterBox);
		TitleRect.VSplitRight(4.0f, &TitleRect, nullptr);
		TitleRect.VSplitLeft(6.0f, nullptr, &TitleRect);

		s_KogMapFilter.SetBuffer(s_aMapFilterBuf, sizeof(s_aMapFilterBuf));
		s_KogMapFilter.SetEmptyText(Localize("Filter map..."));
		Ui()->DoEditBox(&s_KogMapFilter, &FilterBox, 10.0f, IGraphics::CORNER_ALL);

		const char *pSortLabel = s_KogSortMode == 1 ? Localize("Points (High)") : (s_KogSortMode == 2 ? Localize("Points (Low)") : Localize("Order: A-Z"));
		if(DoButton_TabAccent(&s_KogSortButton, pSortLabel, s_KogSortMode != 0, &SortBtn, IGraphics::CORNER_ALL, 3.0f))
			s_KogSortMode = (s_KogSortMode + 1) % 3;

		char aCommonTitle[96];
		str_format(aCommonTitle, sizeof(aCommonTitle), "%s (%d)", Localize("Common unfinished maps"), Kog.NumCommonMaps());
		TextRender()->TextColor(MenuStyle::Warning);
		{
			SLabelProperties TitleProps;
			TitleProps.m_MaxWidth = TitleRect.w;
			TitleProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&TitleRect, aCommonTitle, 11.0f, TEXTALIGN_ML, TitleProps);
		}
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		std::vector<int> vOrder;
		vOrder.reserve(Kog.NumCommonMaps());
		const bool HasFilter = s_aMapFilterBuf[0] != '\0';
		for(int i = 0; i < Kog.NumCommonMaps(); i++)
		{
			if(HasFilter && str_find_nocase(Kog.CommonMap(i).m_aName, s_aMapFilterBuf) == nullptr)
				continue;
			vOrder.push_back(i);
		}
		if(s_KogSortMode == 1)
		{
			std::stable_sort(vOrder.begin(), vOrder.end(), [&](int A, int B) {
				const int Pa = Kog.CommonMap(A).m_Points;
				const int Pb = Kog.CommonMap(B).m_Points;
				if(Pa != Pb)
					return Pa > Pb;
				return str_comp_nocase(Kog.CommonMap(A).m_aName, Kog.CommonMap(B).m_aName) < 0;
			});
		}
		else if(s_KogSortMode == 2)
		{
			std::stable_sort(vOrder.begin(), vOrder.end(), [&](int A, int B) {
				const int Pa = Kog.CommonMap(A).m_Points > 0 ? Kog.CommonMap(A).m_Points : 999999;
				const int Pb = Kog.CommonMap(B).m_Points > 0 ? Kog.CommonMap(B).m_Points : 999999;
				if(Pa != Pb)
					return Pa < Pb;
				return str_comp_nocase(Kog.CommonMap(A).m_aName, Kog.CommonMap(B).m_aName) < 0;
			});
		}

		static CScrollRegion s_KogCommonScroll;
		CScrollRegionParams CommonParams;
		CommonParams.m_ScrollUnit = 24.0f;
		CommonParams.m_ScrollbarMargin = 2.0f;
		s_KogCommonScroll.Begin(&CommonList, &CommonParams);

		if(vOrder.empty())
		{
			CUIRect EmptyLabel;
			CommonList.HSplitTop(46.0f, &EmptyLabel, &CommonList);
			if(s_KogCommonScroll.AddRect(EmptyLabel))
			{
				TextRender()->TextColor(MenuStyle::TextMuted);
				Ui()->DoLabel(&EmptyLabel, Kog.TeamStatusText()[0] != '\0' ? Kog.TeamStatusText() : Localize("No common unfinished maps found"), 10.5f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}
		else
		{
			const float RowH = 22.0f;
			for(int Index : vOrder)
			{
				const CSaguasKog::SMapEntry &Entry = Kog.CommonMap(Index);
				CUIRect ItemRect;
				CommonList.HSplitTop(RowH, &ItemRect, &CommonList);
				CommonList.HSplitTop(2.0f, nullptr, &CommonList);
				if(!s_KogCommonScroll.AddRect(ItemRect))
					continue;
				ItemRect.Draw(RowFill, IGraphics::CORNER_ALL, 3.0f);
				ItemRect.Margin(3.0f, &ItemRect);

				CUIRect PtsCol, CatCol, NameCol = ItemRect;
				NameCol.VSplitRight(58.0f, &NameCol, &PtsCol);
				NameCol.VSplitRight(6.0f, &NameCol, nullptr);
				NameCol.VSplitRight(102.0f, &NameCol, &CatCol);
				NameCol.VSplitRight(6.0f, &NameCol, nullptr);

				SLabelProperties NameProps;
				NameProps.m_MaxWidth = NameCol.w;
				NameProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&NameCol, Entry.m_aName, 10.5f, TEXTALIGN_ML, NameProps);

				if(Entry.m_aCategory[0] != '\0')
				{
					const ColorRGBA CatColor = SaguasCategoryColor(Entry.m_aCategory);
					CatCol.Draw(ColorRGBA(CatColor.r * 0.30f, CatColor.g * 0.30f, CatColor.b * 0.30f, 0.75f), IGraphics::CORNER_ALL, 2.0f);
					TextRender()->TextColor(CatColor);
					SLabelProperties CatProps;
					CatProps.m_MaxWidth = CatCol.w - 4.0f;
					CatProps.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&CatCol, Entry.m_aCategory, 9.0f, TEXTALIGN_MC, CatProps);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
				if(Entry.m_Points > 0)
				{
					char aPts[24];
					str_format(aPts, sizeof(aPts), "%d pts", Entry.m_Points);
					TextRender()->TextColor(MenuStyle::Warning);
					Ui()->DoLabel(&PtsCol, aPts, 10.0f, TEXTALIGN_MR);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
			}
		}
		s_KogCommonScroll.End();
		return;
	}

	// ---------- Individual profile view ----------
	const CSaguasKog::SProfile &Prof = Kog.Profile();
	if(Kog.Status() != CSaguasKog::EStatus::DONE || !Prof.m_Valid)
	{
		MainView.HSplitTop(5.0f, nullptr, &MainView);
		CUIRect Empty;
		MainView.HSplitTop(120.0f, &Empty, &MainView);
		MenuStyle::PanelBorder(Empty, PanelFill, 6.0f);
		const bool Loading = Kog.Status() == CSaguasKog::EStatus::LOADING;
		TextRender()->TextColor(Loading ? MenuStyle::TextSecondary : MenuStyle::TextMuted);
		Ui()->DoLabel(&Empty, Loading ? Kog.StatusText() : Localize("Enter a player name and press Search, or use My profile."), 12.0f, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		return;
	}

	// ---------- Summary card ----------
	MainView.HSplitTop(5.0f, nullptr, &MainView);
	CUIRect Card, CardLeft, CardMid, CardRight;
	MainView.HSplitTop(44.0f, &Card, &MainView);
	MenuStyle::PanelBorder(Card, MenuStyle::Surface, 6.0f);
	Card.Margin(8.0f, &Card);
	Card.VSplitLeft(210.0f, &CardLeft, &Card);
	Card.VSplitRight(176.0f, &CardMid, &CardRight);

	char aBuf[192];
	if(Prof.m_aCountry[0] != '\0')
		str_format(aBuf, sizeof(aBuf), "%s [%s]", Prof.m_aName, Prof.m_aCountry);
	else
		str_copy(aBuf, Prof.m_aName);
	TextRender()->TextColor(MenuStyle::Warning);
	{
		SLabelProperties NameProps;
		NameProps.m_MaxWidth = CardLeft.w;
		NameProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&CardLeft, aBuf, 15.0f, TEXTALIGN_ML, NameProps);
	}
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	if(!IsKog)
	{
		const float Ratio = Prof.m_TotalPoints > 0 ? (float)Prof.m_Points / (float)Prof.m_TotalPoints * 100.0f : 0.0f;
		if(Prof.m_Rank > 0)
			str_format(aBuf, sizeof(aBuf), "%s: %d / %d (%.1f%%)  |  %s: #%d", Localize("Points"), Prof.m_Points, Prof.m_TotalPoints, Ratio, Localize("Rank"), Prof.m_Rank);
		else
			str_format(aBuf, sizeof(aBuf), "%s: %d / %d (%.1f%%)", Localize("Points"), Prof.m_Points, Prof.m_TotalPoints, Ratio);

		CUIRect Line, BarArea, BarBg, BarFill;
		CardMid.HSplitTop(14.0f, &Line, &BarArea);
		TextRender()->TextColor(MenuStyle::Success);
		Ui()->DoLabel(&Line, aBuf, 11.5f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		BarArea.HSplitTop(3.0f, nullptr, &BarArea);
		BarArea.HSplitTop(6.0f, &BarBg, nullptr);
		BarBg.Draw(ColorRGBA(0.10f, 0.13f, 0.20f, 0.95f), IGraphics::CORNER_ALL, 3.0f);
		const float FillW = std::clamp(Ratio / 100.0f, 0.0f, 1.0f) * BarBg.w;
		if(FillW >= 1.0f)
		{
			BarBg.VSplitLeft(FillW, &BarFill, nullptr);
			BarFill.Draw(MenuStyle::Success, IGraphics::CORNER_ALL, 3.0f);
		}

		if(Prof.m_TeamRank > 0)
			str_format(aBuf, sizeof(aBuf), "%s: %d pts  |  #%d", Localize("Team"), Prof.m_TeamPoints, Prof.m_TeamRank);
		else
			str_format(aBuf, sizeof(aBuf), "%s: %d pts", Localize("Team"), Prof.m_TeamPoints);
		TextRender()->TextColor(MenuStyle::Link);
		Ui()->DoLabel(&CardRight, aBuf, 11.5f, TEXTALIGN_MR);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	else
	{
		if(Prof.m_Rank > 0)
			str_format(aBuf, sizeof(aBuf), "%s: %d  |  %s: #%d", Localize("Points"), Prof.m_Points, Localize("Rank"), Prof.m_Rank);
		else
			str_format(aBuf, sizeof(aBuf), "%s: %d", Localize("Points"), Prof.m_Points);
		CUIRect Line, SubLine;
		CardMid.HSplitTop(14.0f, &Line, &CardMid);
		TextRender()->TextColor(MenuStyle::Success);
		Ui()->DoLabel(&Line, aBuf, 11.5f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		CardMid.HSplitTop(3.0f, nullptr, &CardMid);
		CardMid.HSplitTop(12.0f, &SubLine, nullptr);
		str_format(aBuf, sizeof(aBuf), "%s: %d  |  PvP: %d", Localize("Season"), Prof.m_SeasonPoints, (int)Prof.m_PvPPoints);
		TextRender()->TextColor(MenuStyle::TextSecondary);
		Ui()->DoLabel(&SubLine, aBuf, 10.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		const int64_t Hours = Prof.m_TimeWasted / 3600;
		const int Mins = (int)((Prof.m_TimeWasted % 3600) / 60);
		str_format(aBuf, sizeof(aBuf), "%s: %dh %02dm", Localize("Time"), (int)Hours, Mins);
		CUIRect Line1, Line2;
		CardRight.HSplitTop(14.0f, &Line1, &CardRight);
		CardRight.HSplitTop(3.0f, nullptr, &CardRight);
		CardRight.HSplitTop(12.0f, &Line2, nullptr);
		TextRender()->TextColor(MenuStyle::Link);
		Ui()->DoLabel(&Line1, aBuf, 11.0f, TEXTALIGN_MR);
		TextRender()->TextColor(MenuStyle::TextSecondary);
		str_format(aBuf, sizeof(aBuf), "%s: %d", Localize("Maps finished"), Prof.m_MapsFinished);
		Ui()->DoLabel(&Line2, aBuf, 10.0f, TEXTALIGN_MR);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	// ---------- Categories and latest finishes ----------
	MainView.HSplitTop(5.0f, nullptr, &MainView);
	CUIRect LeftCol, RightCol;
	MainView.VSplitMid(&LeftCol, &RightCol, 6.0f);
	MenuStyle::PanelBorder(LeftCol, PanelFill, 6.0f);
	MenuStyle::PanelBorder(RightCol, PanelFill, 6.0f);
	LeftCol.Margin(3.0f, &LeftCol);
	RightCol.Margin(3.0f, &RightCol);

	CUIRect LeftHeader, LeftList;
	LeftCol.HSplitTop(20.0f, &LeftHeader, &LeftList);
	LeftList.HSplitTop(2.0f, nullptr, &LeftList);
	LeftHeader.Draw(HeaderBand, IGraphics::CORNER_ALL, 3.0f);

	static int s_KogLeftTab = 0; // 0 = categories, 1 = teammates
	static CButtonContainer s_aLeftTabButtons[2];
	{
		CUIRect CatTab = LeftHeader;
		LeftHeader.VSplitLeft(LeftHeader.w * 0.5f, &CatTab, &LeftHeader);
		CatTab.Margin(1.0f, &CatTab);
		LeftHeader.Margin(1.0f, &LeftHeader);
		if(DoButton_TabAccent(&s_aLeftTabButtons[0], Localize("Categories"), s_KogLeftTab == 0, &CatTab, IGraphics::CORNER_L, 3.0f))
			s_KogLeftTab = 0;
		char aTeamTab[64];
		str_format(aTeamTab, sizeof(aTeamTab), "%s (%d)", Localize("Teammates"), Prof.m_NumTeammates);
		if(DoButton_TabAccent(&s_aLeftTabButtons[1], aTeamTab, s_KogLeftTab == 1, &LeftHeader, IGraphics::CORNER_R, 3.0f))
			s_KogLeftTab = 1;
	}
	const int LeftTab = s_KogLeftTab;

	static CScrollRegion s_KogCatScroll;
	CScrollRegionParams CatParams;
	CatParams.m_ScrollUnit = 24.0f;
	CatParams.m_ScrollbarMargin = 2.0f;
	s_KogCatScroll.Begin(&LeftList, &CatParams);

	if(LeftTab == 0)
	{
		if(IsKog)
		{
			const float RowH = 24.0f;
			for(int i = 0; i < Prof.m_NumCategories; i++)
			{
				const CSaguasKog::SCategory &Cat = Prof.m_aCategories[i];
				CUIRect ItemRect;
				LeftList.HSplitTop(RowH, &ItemRect, &LeftList);
				LeftList.HSplitTop(2.0f, nullptr, &LeftList);
				if(!s_KogCatScroll.AddRect(ItemRect))
					continue;
				ItemRect.Draw(RowFill, IGraphics::CORNER_ALL, 3.0f);
				ItemRect.Margin(3.0f, &ItemRect);

				CUIRect Line, BarArea, NameCol, StatsCol;
				ItemRect.HSplitTop(12.0f, &Line, &BarArea);
				Line.VSplitLeft(Line.w * 0.42f, &NameCol, &StatsCol);
				TextRender()->TextColor(SaguasCategoryColor(Cat.m_aName));
				Ui()->DoLabel(&NameCol, Cat.m_aName, 10.5f, TEXTALIGN_ML);
				char aStats[64];
				if(Cat.m_Total > 0)
					str_format(aStats, sizeof(aStats), "%d / %d (%.1f%%)", Cat.m_Points, Cat.m_Total, 100.0f * (float)Cat.m_Points / (float)Cat.m_Total);
				else
					str_copy(aStats, "0 / 0");
				TextRender()->TextColor(MenuStyle::TextSecondary);
				Ui()->DoLabel(&StatsCol, aStats, 10.0f, TEXTALIGN_MR);
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				BarArea.HSplitTop(4.0f, &BarArea, nullptr);
				BarArea.Draw(ColorRGBA(0.10f, 0.13f, 0.20f, 0.9f), IGraphics::CORNER_ALL, 2.0f);
				const float FillW = (Cat.m_Total > 0 ? std::clamp((float)Cat.m_Points / (float)Cat.m_Total, 0.0f, 1.0f) : 0.0f) * BarArea.w;
				if(FillW >= 1.0f)
				{
					CUIRect BarFill;
					BarArea.VSplitLeft(FillW, &BarFill, nullptr);
					BarFill.Draw(SaguasCategoryColor(Cat.m_aName), IGraphics::CORNER_ALL, 2.0f);
				}
			}
		}
		else
		{
			const float RowH = 21.0f;
			for(int i = 0; i < Prof.m_NumCategories; i++)
			{
				const CSaguasKog::SCategory &Cat = Prof.m_aCategories[i];
				CUIRect ItemRect;
				LeftList.HSplitTop(RowH, &ItemRect, &LeftList);
				LeftList.HSplitTop(2.0f, nullptr, &LeftList);
				if(!s_KogCatScroll.AddRect(ItemRect))
					continue;
				ItemRect.Draw(RowFill, IGraphics::CORNER_ALL, 3.0f);
				ItemRect.Margin(3.0f, &ItemRect);

				CUIRect NameCol, StatsCol;
				ItemRect.VSplitLeft(ItemRect.w * 0.45f, &NameCol, &StatsCol);
				TextRender()->TextColor(SaguasCategoryColor(Cat.m_aName));
				Ui()->DoLabel(&NameCol, Cat.m_aName, 10.5f, TEXTALIGN_ML);
				char aStats[64];
				if(Cat.m_Rank > 0)
					str_format(aStats, sizeof(aStats), "%d / %d pts (#%d)", Cat.m_Points, Cat.m_Total, Cat.m_Rank);
				else
					str_format(aStats, sizeof(aStats), "%d / %d pts", Cat.m_Points, Cat.m_Total);
				TextRender()->TextColor(ColorRGBA(0.86f, 0.89f, 0.95f, 1.0f));
				Ui()->DoLabel(&StatsCol, aStats, 10.5f, TEXTALIGN_MR);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}
	}
	else
	{
		if(Prof.m_NumTeammates == 0)
		{
			CUIRect EmptyLabel;
			LeftList.HSplitTop(30.0f, &EmptyLabel, &LeftList);
			if(s_KogCatScroll.AddRect(EmptyLabel))
			{
				TextRender()->TextColor(MenuStyle::TextMuted);
				Ui()->DoLabel(&EmptyLabel, Localize("No teammates found."), 10.5f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}
		else
		{
			const float RowH = 21.0f;
			for(int i = 0; i < Prof.m_NumTeammates; i++)
			{
				const CSaguasKog::STeammate &Mate = Prof.m_aTeammates[i];
				CUIRect ItemRect;
				LeftList.HSplitTop(RowH, &ItemRect, &LeftList);
				LeftList.HSplitTop(2.0f, nullptr, &LeftList);
				if(!s_KogCatScroll.AddRect(ItemRect))
					continue;
				ItemRect.Draw(RowFill, IGraphics::CORNER_ALL, 3.0f);
				ItemRect.Margin(3.0f, &ItemRect);

				CUIRect NumberCol, NameCol, FinishesCol;
				NumberCol = ItemRect;
				NumberCol.VSplitLeft(22.0f, &NumberCol, &ItemRect);
				ItemRect.VSplitRight(84.0f, &NameCol, &FinishesCol);
				char aNum[16];
				str_format(aNum, sizeof(aNum), "%d.", i + 1);
				TextRender()->TextColor(MenuStyle::TextMuted);
				Ui()->DoLabel(&NumberCol, aNum, 10.5f, TEXTALIGN_ML);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				{
					SLabelProperties NameProps;
					NameProps.m_MaxWidth = NameCol.w;
					NameProps.m_EllipsisAtEnd = true;
					Ui()->DoLabel(&NameCol, Mate.m_aName, 10.5f, TEXTALIGN_ML, NameProps);
				}
				char aFin[32];
				str_format(aFin, sizeof(aFin), Localize("%d finishes"), Mate.m_Finishes);
				TextRender()->TextColor(MenuStyle::TextSecondary);
				Ui()->DoLabel(&FinishesCol, aFin, 10.0f, TEXTALIGN_MR);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}
	}
	s_KogCatScroll.End();

	// Right column: latest finishes
	CUIRect RightHeader, RightList;
	RightCol.HSplitTop(20.0f, &RightHeader, &RightList);
	RightList.HSplitTop(2.0f, nullptr, &RightList);
	RightHeader.Draw(HeaderBand, IGraphics::CORNER_ALL, 3.0f);
	TextRender()->TextColor(MenuStyle::Link);
	Ui()->DoLabel(&RightHeader, Localize("Latest finishes"), 11.5f, TEXTALIGN_MC);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	static CScrollRegion s_KogFinishScroll;
	CScrollRegionParams FinParams;
	FinParams.m_ScrollUnit = 24.0f;
	FinParams.m_ScrollbarMargin = 2.0f;
	s_KogFinishScroll.Begin(&RightList, &FinParams);

	if(Prof.m_NumFinishes == 0)
	{
		CUIRect EmptyLabel;
		RightList.HSplitTop(30.0f, &EmptyLabel, &RightList);
		if(s_KogFinishScroll.AddRect(EmptyLabel))
		{
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&EmptyLabel, Localize("No recent finishes."), 10.5f, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}
	else
	{
		const float RowH = 21.0f;
		for(int i = 0; i < Prof.m_NumFinishes; i++)
		{
			const CSaguasKog::SFinish &Fin = Prof.m_aFinishes[i];
			CUIRect ItemRect;
			RightList.HSplitTop(RowH, &ItemRect, &RightList);
			RightList.HSplitTop(2.0f, nullptr, &RightList);
			if(!s_KogFinishScroll.AddRect(ItemRect))
				continue;
			ItemRect.Draw(RowFill, IGraphics::CORNER_ALL, 3.0f);
			ItemRect.Margin(3.0f, &ItemRect);

			CUIRect MapCol, TypeCol, TimeCol;
			MapCol = ItemRect;
			MapCol.VSplitLeft(MapCol.w * 0.44f, &MapCol, &ItemRect);
			ItemRect.VSplitLeft(ItemRect.w * 0.5f, &TypeCol, &TimeCol);
			{
				SLabelProperties MapProps;
				MapProps.m_MaxWidth = MapCol.w - 4.0f;
				MapProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&MapCol, Fin.m_aMap, 10.5f, TEXTALIGN_ML, MapProps);
			}
			if(!IsKog)
			{
				TextRender()->TextColor(ColorRGBA(0.62f, 0.68f, 0.90f, 0.95f));
				Ui()->DoLabel(&TypeCol, Fin.m_aType, 10.0f, TEXTALIGN_MC);
			}
			else
			{
				char aCount[24];
				str_format(aCount, sizeof(aCount), "x%d", Fin.m_Count);
				TextRender()->TextColor(MenuStyle::Warning);
				Ui()->DoLabel(&TypeCol, aCount, 10.0f, TEXTALIGN_MC);
			}
			char aTime[32];
			SaguasFormatTime(Fin.m_Time, aTime, sizeof(aTime));
			TextRender()->TextColor(MenuStyle::Success);
			Ui()->DoLabel(&TimeCol, aTime, 10.5f, TEXTALIGN_MR);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}
	s_KogFinishScroll.End();
}
