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
#include <game/localization.h>

#include <algorithm>
#include <cmath>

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

	if(g_Config.m_SgSettingsTab < 0 || g_Config.m_SgSettingsTab > 4)
		g_Config.m_SgSettingsTab = 0;

	MainView.HSplitTop(26.0f, &Tabs, &MainView);
	static CButtonContainer s_aTabButtons[5];
	static const char *s_apTabNames[5] = {"Input", "Badge", "Twitch", "KoG", "Screen"};
	for(int i = 0; i < 5; i++)
	{
		CUIRect Tab;
		Tabs.VSplitLeft(Tabs.w / (5 - i), &Tab, &Tabs);
		Tab.Margin(1.0f, &Tab);
		int Corner = IGraphics::CORNER_NONE;
		if(i == 0)
			Corner = IGraphics::CORNER_L;
		if(i == 4)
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
	else
		RenderSettingsSaguasScreen(Content);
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
	CUIRect Label, Row, Input, Button, Card;
	const float Rounding = 5.0f;
	CSaguasKog &Kog = GameClient()->m_SaguasKog;

	MenuStyle::SectionHeader(Ui(), TextRender(), &MainView, Localize("KoG stats"));
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Player"));

	MainView.HSplitTop(24.0f, &Row, &MainView);
	Row.VSplitLeft(Row.w - 100.0f, &Input, &Row);
	Row.VSplitLeft(8.0f, nullptr, &Row);
	Button = Row;

	static CLineInput s_KogPlayerInput;
	s_KogPlayerInput.SetBuffer(g_Config.m_SgKogPlayer, sizeof(g_Config.m_SgKogPlayer));
	s_KogPlayerInput.SetEmptyText(Localize("player name"));
	Ui()->DoEditBox(&s_KogPlayerInput, &Input, 13.0f, IGraphics::CORNER_ALL);
	const bool KogEnterPressed = Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER);

	static CButtonContainer s_KogSearchButton;
	if(KogEnterPressed || DoButton_Menu(&s_KogSearchButton, Localize("Search"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.55f, 0.42f, 0.12f, 0.95f)))
		Kog.Search(g_Config.m_SgKogPlayer);

	if(Kog.Status() != CSaguasKog::EStatus::DONE)
	{
		MainView.HSplitTop(10.0f, nullptr, &MainView);
		MainView.HSplitTop(16.0f, &Label, &MainView);
		TextRender()->TextColor(MenuStyle::TextSecondary);
		Ui()->DoLabel(&Label, Kog.StatusText(), 12.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		MainView.HSplitTop(6.0f, nullptr, &MainView);
		MainView.HSplitTop(14.0f, &Label, &MainView);
		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&Label, Localize("Data from kog.tw"), 10.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		return;
	}

	MainView.HSplitTop(8.0f, nullptr, &MainView);
	MainView.HSplitTop(60.0f, &Card, &MainView);
	MenuStyle::PanelBorder(Card, MenuStyle::Surface);

	CUIRect CardInner = Card;
	CardInner.Margin(10.0f, &CardInner);
	CUIRect NameArea, PointsArea;
	CardInner.VSplitLeft(CardInner.w - 280.0f, &NameArea, &PointsArea);
	CUIRect NameTop, NameBottom, PointsTop, PointsBottom;
	NameArea.HSplitTop(20.0f, &NameTop, &NameBottom);
	PointsArea.HSplitTop(20.0f, &PointsTop, &PointsBottom);

	char aBuf[160];
	Ui()->DoLabel(&NameTop, Kog.Name(), 18.0f, TEXTALIGN_ML);
	TextRender()->TextColor(MenuStyle::TextSecondary);
	str_format(aBuf, sizeof(aBuf), "%s %d", Localize("Rank"), Kog.Rank());
	Ui()->DoLabel(&NameBottom, aBuf, 11.0f, TEXTALIGN_ML);

	str_format(aBuf, sizeof(aBuf), "%s %d   %s %d", Localize("Points"), Kog.Points(), Localize("Season"), Kog.SeasonPoints());
	Ui()->DoLabel(&PointsTop, aBuf, 13.0f, TEXTALIGN_MR);
	str_format(aBuf, sizeof(aBuf), "%s %d", Localize("Fixed"), Kog.FixedPoints());
	Ui()->DoLabel(&PointsBottom, aBuf, 11.0f, TEXTALIGN_MR);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	MainView.HSplitTop(10.0f, nullptr, &MainView);
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Maps finished"));

	MainView.HSplitTop(4.0f, nullptr, &MainView);
	MainView.HSplitTop(16.0f, &Row, &MainView);
	static const char *s_apDifficultyNames[7] = {"Sol", "Easy", "Main", "Hard", "Ins", "Ext", "Mod"};
	TextRender()->TextColor(MenuStyle::TextMuted);
	for(int i = 0; i < 7; i++)
	{
		CUIRect Cell;
		Row.VSplitLeft(Row.w / (7 - i), &Cell, &Row);
		Ui()->DoLabel(&Cell, s_apDifficultyNames[i], 10.0f, TEXTALIGN_MC);
	}
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	MainView.HSplitTop(20.0f, &Row, &MainView);
	for(int i = 0; i < 7; i++)
	{
		CUIRect Cell;
		Row.VSplitLeft(Row.w / (7 - i), &Cell, &Row);
		const CSaguasKog::SDifficulty &Difficulty = Kog.Difficulty(i);
		if(Difficulty.m_Total <= 0)
		{
			Ui()->DoLabel(&Cell, "-", 13.0f, TEXTALIGN_MC);
			continue;
		}
		str_format(aBuf, sizeof(aBuf), "%d / %d", Difficulty.m_Finished, Difficulty.m_Total);
		const bool Complete = Difficulty.m_Finished >= Difficulty.m_Total;
		TextRender()->TextColor(Complete ? MenuStyle::Success : TextRender()->DefaultTextColor());
		Ui()->DoLabel(&Cell, aBuf, 13.0f, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	MainView.HSplitTop(12.0f, nullptr, &MainView);
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("Top 10 teammates"));

	MainView.HSplitTop(2.0f, nullptr, &MainView);
	if(Kog.NumTeammates() == 0)
	{
		MainView.HSplitTop(16.0f, &Label, &MainView);
		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&Label, Localize("No teammates found."), 11.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	else
	{
		CUIRect List;
		MainView.HSplitTop(90.0f, &List, &MainView);
		CUIRect LeftColumn, RightColumn;
		List.VSplitLeft(List.w * 0.5f - 10.0f, &LeftColumn, &List);
		List.VSplitLeft(20.0f, nullptr, &List);
		RightColumn = List;

		for(int Col = 0; Col < 2; Col++)
		{
			CUIRect Column = Col == 0 ? LeftColumn : RightColumn;
			for(int RowIndex = 0; RowIndex < 5; RowIndex++)
			{
				const int Index = Col * 5 + RowIndex;
				if(Index >= Kog.NumTeammates())
					break;

				CUIRect Item;
				Column.HSplitTop(18.0f, &Item, &Column);
				if(Index % 2 == 0)
					Item.Draw(MenuStyle::RowAlt, IGraphics::CORNER_ALL, 3.0f);

				CUIRect Number, Name, Finishes;
				Item.VSplitLeft(22.0f, &Number, &Item);
				Item.VSplitLeft(Item.w - 40.0f, &Name, &Finishes);

				char aNumber[16];
				str_format(aNumber, sizeof(aNumber), "%d.", Index + 1);
				TextRender()->TextColor(MenuStyle::TextMuted);
				Ui()->DoLabel(&Number, aNumber, 11.0f, TEXTALIGN_ML);
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				char aName[64];
				str_utf8_truncate(aName, sizeof(aName), Kog.Teammate(Index).m_aName, 30);
				Ui()->DoLabel(&Name, aName, 12.0f, TEXTALIGN_ML);

				char aFinishes[16];
				str_format(aFinishes, sizeof(aFinishes), "%d", Kog.Teammate(Index).m_Finishes);
				TextRender()->TextColor(MenuStyle::TextSecondary);
				Ui()->DoLabel(&Finishes, aFinishes, 11.0f, TEXTALIGN_MR);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}
	}

	MainView.HSplitTop(10.0f, nullptr, &MainView);
	MainView.HSplitTop(14.0f, &Label, &MainView);
	TextRender()->TextColor(MenuStyle::TextMuted);
	Ui()->DoLabel(&Label, Localize("Data from kog.tw"), 10.0f, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
}
