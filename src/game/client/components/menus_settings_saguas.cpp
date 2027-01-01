/* Saguas settings: a row of categories, the pages of the category below it, and cards with the settings. */

#include "menus.h"
#include "menus_style.h"

#include <base/str.h>
#include <base/time.h>

#include <engine/graphics.h>
#include <engine/font_icons.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <game/client/components/saguas_account.h>
#include <game/client/components/saguas_inputs.h>
#include <game/client/components/saguas_kog.h>
#include <game/client/components/saguas_translate.h>
#include <game/client/animstate.h>
#include <game/client/gameclient.h>
#include <game/client/lineinput.h>
#include <game/client/ui.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>
#include <game/version.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <vector>

namespace
{
	int *ModeAmount(int Mode)
	{
		switch(Mode)
		{
		case SG_INPUTS_ACLIENT: return &g_Config.m_SgAclientInputAmount;
		case SG_INPUTS_AX30: return &g_Config.m_SgAx30InputAmount;
		case SG_INPUTS_AXV2: return &g_Config.m_SgAxv2InputAmount;
		case SG_INPUTS_AXV3: return &g_Config.m_SgAxv3InputAmount;
		default: return nullptr;
		}
	}

	int *ModeOthers(int Mode)
	{
		switch(Mode)
		{
		case SG_INPUTS_ACLIENT: return &g_Config.m_SgAclientInputOthers;
		case SG_INPUTS_AX30: return &g_Config.m_SgAx30InputOthers;
		case SG_INPUTS_AXV2: return &g_Config.m_SgAxv2InputOthers;
		case SG_INPUTS_AXV3: return &g_Config.m_SgAxv3InputOthers;
		default: return nullptr;
		}
	}

	int *ModeOthersAmount(int Mode)
	{
		switch(Mode)
		{
		case SG_INPUTS_ACLIENT: return &g_Config.m_SgAclientInputOthersAmount;
		case SG_INPUTS_AX30: return &g_Config.m_SgAx30InputOthersAmount;
		case SG_INPUTS_AXV2: return &g_Config.m_SgAxv2InputOthersAmount;
		case SG_INPUTS_AXV3: return &g_Config.m_SgAxv3InputOthersAmount;
		default: return nullptr;
		}
	}

	int *ModeInterpolation(int Mode)
	{
		switch(Mode)
		{
		case SG_INPUTS_ACLIENT: return &g_Config.m_SgAclientInputInterpolation;
		case SG_INPUTS_AX30: return &g_Config.m_SgAx30InputInterpolation;
		case SG_INPUTS_AXV2: return &g_Config.m_SgAxv2InputInterpolation;
		case SG_INPUTS_AXV3: return &g_Config.m_SgAxv3InputInterpolation;
		default: return nullptr;
		}
	}

	int *ModeAdaptiveJitter(int Mode)
	{
		switch(Mode)
		{
		case SG_INPUTS_AX30: return &g_Config.m_SgAx30AdaptiveJitter;
		case SG_INPUTS_AXV2: return &g_Config.m_SgAxv2AdaptiveJitter;
		case SG_INPUTS_AXV3: return &g_Config.m_SgAxv3AdaptiveJitter;
		default: return nullptr;
		}
	}

	int *ModeCollisionClamp(int Mode)
	{
		switch(Mode)
		{
		case SG_INPUTS_AX30: return &g_Config.m_SgAx30CollisionClamp;
		case SG_INPUTS_AXV2: return &g_Config.m_SgAxv2CollisionClamp;
		case SG_INPUTS_AXV3: return &g_Config.m_SgAxv3CollisionClamp;
		default: return nullptr;
		}
	}

	void DefaultModeAmount(int Mode)
	{
		int *pAmount = ModeAmount(Mode);
		if(pAmount && *pAmount == 0)
			*pAmount = 100;
	}

	// Icons of the bundled Font Awesome font that have no FontIcon constant.
	constexpr const char *ICON_GAMEPAD = "\uF11B";
	constexpr const char *ICON_BELL = "\uF0F3";
	constexpr const char *ICON_DISPLAY = "\uF390";
	constexpr const char *ICON_MICROPHONE = "\uF130";
	constexpr const char *ICON_TROPHY = "\uF091";
	constexpr const char *ICON_MEDAL = "\uF5A2";
	constexpr const char *ICON_LANGUAGE = "\uF1AB";

	// Shared layout of all Saguas settings pages.
	constexpr float CARD_PADDING = 10.0f;
	constexpr float CARD_ROUNDING = 9.0f;
	constexpr float CARD_TITLE_HEIGHT = 24.0f;
	constexpr float CARD_SPACING = 10.0f;
	constexpr float ROW_HEIGHT = 26.0f;
	constexpr float TALL_ROW_HEIGHT = 34.0f; // with a description below the label
	constexpr float SLIDER_HEIGHT = 36.0f;
	constexpr float NOTE_HEIGHT = 26.0f;

	void SaguasLabel(CUi *pUi, ITextRender *pTextRender, const CUIRect &Rect, const char *pText, float Size, int Align, const ColorRGBA &Color)
	{
		pTextRender->TextColor(Color);
		pUi->DoLabel(&Rect, pText, Size, Align);
		pTextRender->TextColor(pTextRender->DefaultTextColor());
	}

	// Cuts a card for ContentHeight units of rows from the top of pView and returns its content area.
	CUIRect SaguasCard(CUi *pUi, ITextRender *pTextRender, CUIRect *pView, float ContentHeight, const char *pTitle = nullptr)
	{
		CUIRect Card, Title, Mark;
		pView->HSplitTop(2.0f * CARD_PADDING + (pTitle != nullptr ? CARD_TITLE_HEIGHT : 0.0f) + ContentHeight, &Card, pView);
		pView->HSplitTop(CARD_SPACING, nullptr, pView);
		MenuStyle::PanelBorder(Card, MenuStyle::Surface, CARD_ROUNDING);
		Card.VMargin(14.0f, &Card);
		Card.HMargin(CARD_PADDING, &Card);
		if(pTitle != nullptr)
		{
			Card.HSplitTop(CARD_TITLE_HEIGHT, &Title, &Card);
			Title.h -= 6.0f;
			Title.VSplitLeft(3.0f, &Mark, &Title);
			Title.VSplitLeft(7.0f, nullptr, &Title);
			Mark.HMargin(2.0f, &Mark);
			Mark.Draw(MenuStyle::Link, IGraphics::CORNER_ALL, 1.5f);
			SaguasLabel(pUi, pTextRender, Title, pTitle, 13.0f, TEXTALIGN_ML, pTextRender->DefaultTextColor());
		}
		return Card;
	}

	// Cards side by side, or below each other when there is no room for two columns.
	class CSaguasColumns
	{
		CUIRect *m_pView;
		CUIRect m_Left;
		CUIRect m_Right;
		bool m_Two;

	public:
		explicit CSaguasColumns(CUIRect *pView) :
			m_pView(pView), m_Two(pView->w >= 640.0f)
		{
			pView->VSplitMid(&m_Left, &m_Right, CARD_SPACING);
		}
		CUIRect *Left() { return m_Two ? &m_Left : m_pView; }
		CUIRect *Right() { return m_Two ? &m_Right : m_pView; }
		// Continues the view below the longer column.
		void End()
		{
			if(m_Two)
				m_pView->HSplitTop(std::max(m_Left.y, m_Right.y) - m_pView->y, nullptr, m_pView);
		}
	};

	CUIRect SaguasRow(CUIRect *pCard, float Height = ROW_HEIGHT)
	{
		CUIRect Row;
		pCard->HSplitTop(Height, &Row, pCard);
		return Row;
	}

	// Small explanation at the end of a card. Wraps to two lines.
	void SaguasNote(CUi *pUi, ITextRender *pTextRender, CUIRect *pCard, const char *pText, const ColorRGBA &Color = MenuStyle::TextMuted)
	{
		const CUIRect Row = SaguasRow(pCard, NOTE_HEIGHT);
		SLabelProperties Props;
		Props.m_MaxWidth = Row.w;
		pTextRender->TextColor(Color);
		pUi->DoLabel(&Row, pText, 9.5f, TEXTALIGN_ML, Props);
		pTextRender->TextColor(pTextRender->DefaultTextColor());
	}

	void SaguasToggleRow(CUi *pUi, ITextRender *pTextRender, const void *pId, const CUIRect &Row, const char *pLabel, int *pValue, bool Enabled = true, const char *pDescription = nullptr)
	{
		if(Enabled && pUi->DoButtonLogic(pId, *pValue, &Row, BUTTONFLAG_LEFT))
			*pValue = *pValue ? 0 : 1;

		const bool On = *pValue != 0;
		if(Enabled && (pUi->HotItem() == pId || pUi->CheckActiveItem(pId)))
		{
			CUIRect Highlight;
			Row.VMargin(-6.0f, &Highlight);
			Highlight.Draw(MenuStyle::TabHover, IGraphics::CORNER_ALL, 4.0f);
		}

		constexpr float SwitchW = 30.0f;
		constexpr float SwitchH = 15.0f;
		CUIRect Label, Switch;
		Row.VSplitRight(SwitchW, &Label, &Switch);
		Label.VSplitRight(8.0f, &Label, nullptr);
		Switch.HMargin((Switch.h - SwitchH) / 2.0f, &Switch);

		if(pDescription != nullptr)
		{
			CUIRect Description;
			Label.HMargin(3.0f, &Label);
			Label.HSplitTop(15.0f, &Label, &Description);
			SaguasLabel(pUi, pTextRender, Description, pDescription, 9.5f, TEXTALIGN_ML, MenuStyle::TextMuted);
		}
		const ColorRGBA LabelColor = !Enabled ? MenuStyle::TextMuted : (On ? pTextRender->DefaultTextColor() : MenuStyle::TextSecondary);
		SaguasLabel(pUi, pTextRender, Label, pLabel, 11.5f, TEXTALIGN_ML, LabelColor);

		const float Alpha = Enabled ? 1.0f : 0.4f;
		const ColorRGBA TrackColor = On ? MenuStyle::AccentBright : MenuStyle::TextMuted.WithMultipliedAlpha(0.35f);
		Switch.Draw(TrackColor.WithMultipliedAlpha(Alpha), IGraphics::CORNER_ALL, SwitchH / 2.0f);
		CUIRect Knob;
		Switch.Margin(2.0f, &Knob);
		if(On)
			Knob.x += Knob.w - Knob.h;
		Knob.w = Knob.h;
		Knob.Draw(pTextRender->DefaultTextColor().WithMultipliedAlpha(Alpha), IGraphics::CORNER_ALL, Knob.h / 2.0f);
	}

	void SaguasSliderRow(CUi *pUi, ITextRender *pTextRender, const void *pId, const CUIRect &Row, const char *pLabel, int *pValue, int Min, int Max, const char *pSuffix = "", bool Enabled = true)
	{
		constexpr float KnobDiameter = 11.0f;
		CUIRect LabelRow, Track;
		Row.HSplitTop(18.0f, &LabelRow, &Track);
		Track.y += 5.0f;
		Track.h = 4.0f;

		const float TravelMin = Track.x + KnobDiameter / 2.0f;
		const float Travel = std::max(1.0f, Track.w - KnobDiameter);
		if(Enabled)
		{
			CUIRect Hit;
			Track.HMargin(-6.0f, &Hit);
			const bool Inside = pUi->MouseHovered(&Hit);
			bool Grabbed = false;
			if(pUi->CheckActiveItem(pId))
			{
				if(pUi->MouseButton(0))
				{
					Grabbed = true;
					if(pUi->Input()->ShiftIsPressed())
						pUi->SetMouseSlow(true);
				}
				else
				{
					pUi->SetActiveItem(nullptr);
				}
			}
			else if(pUi->HotItem() == pId && Inside && pUi->MouseButtonClicked(0))
			{
				pUi->SetActiveItem(pId);
				Grabbed = true;
			}
			if(Inside && !pUi->MouseButton(0))
				pUi->SetHotItem(pId);

			if(Grabbed)
			{
				const float GrabbedRel = std::clamp((pUi->MouseX() - TravelMin) / Travel, 0.0f, 1.0f);
				*pValue = std::clamp(Min + (int)std::lround(GrabbedRel * (float)(Max - Min)), Min, Max);
			}
		}

		const bool Hovered = Enabled && (pUi->HotItem() == pId || pUi->CheckActiveItem(pId));
		const float Alpha = Enabled ? 1.0f : 0.4f;
		const float Rel = std::clamp((float)(*pValue - Min) / (float)(Max - Min), 0.0f, 1.0f);
		const float KnobCenter = TravelMin + Travel * Rel;

		CUIRect ValueLabel;
		LabelRow.VSplitRight(60.0f, &LabelRow, &ValueLabel);
		char aValue[32];
		str_format(aValue, sizeof(aValue), "%d%s", *pValue, pSuffix);
		SaguasLabel(pUi, pTextRender, LabelRow, pLabel, 11.5f, TEXTALIGN_ML, Enabled ? MenuStyle::TextSecondary : MenuStyle::TextMuted);
		SaguasLabel(pUi, pTextRender, ValueLabel, aValue, 11.5f, TEXTALIGN_MR, Enabled ? pTextRender->DefaultTextColor() : MenuStyle::TextMuted);

		Track.Draw(MenuStyle::TextMuted.WithMultipliedAlpha(0.35f * Alpha), IGraphics::CORNER_ALL, 2.0f);
		CUIRect Fill = Track;
		Fill.w = KnobCenter - Track.x;
		Fill.Draw(MenuStyle::AccentBright.WithMultipliedAlpha(Alpha), IGraphics::CORNER_ALL, 2.0f);

		const float KnobSize = Hovered ? KnobDiameter + 2.0f : KnobDiameter;
		CUIRect Knob;
		Knob.w = Knob.h = KnobSize;
		Knob.x = KnobCenter - KnobSize / 2.0f;
		Knob.y = Track.y + (Track.h - KnobSize) / 2.0f;
		Knob.Draw(Enabled ? pTextRender->DefaultTextColor() : MenuStyle::TextMuted, IGraphics::CORNER_ALL, KnobSize / 2.0f);
	}

	// Draws the label of a row and returns the right aligned area for its control.
	CUIRect SaguasFieldRow(CUi *pUi, ITextRender *pTextRender, const CUIRect &Row, const char *pLabel, float FieldWidth)
	{
		CUIRect Label, Field;
		Row.VSplitRight(FieldWidth, &Label, &Field);
		Label.VSplitRight(8.0f, &Label, nullptr);
		Field.HMargin(1.0f, &Field);
		SaguasLabel(pUi, pTextRender, Label, pLabel, 11.5f, TEXTALIGN_ML, MenuStyle::TextSecondary);
		return Field;
	}

	void SaguasKeyRow(CUi *pUi, ITextRender *pTextRender, CKeyBinder &KeyBinder, CButtonContainer *pReaderButton, CButtonContainer *pClearButton, const CUIRect &Row, const char *pLabel, int *pKey, int *pModifierMask)
	{
		const CUIRect KeyArea = SaguasFieldRow(pUi, pTextRender, Row, pLabel, 180.0f);
		const CKeyBinder::CKeyReaderResult Result = KeyBinder.DoKeyReader(pReaderButton, pClearButton, &KeyArea, CBindSlot(*pKey, *pModifierMask), false);
		if(!Result.m_Aborted)
		{
			*pKey = Result.m_Bind.m_Key;
			*pModifierMask = Result.m_Bind.m_ModifierMask;
		}
	}

	int SegmentCorners(int Index, int Count)
	{
		return (Index == 0 ? IGraphics::CORNER_L : IGraphics::CORNER_NONE) | (Index == Count - 1 ? IGraphics::CORNER_R : IGraphics::CORNER_NONE);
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
			return ColorRGBA(0.82f, 0.89f, 0.98f, 1.0f);
		if(str_comp_nocase(pName, "Novice") == 0 || str_comp_nocase(pName, "Easy") == 0)
			return ColorRGBA(0.20f, 0.80f, 0.38f, 1.0f);
		if(str_comp_nocase(pName, "Moderate") == 0 || str_comp_nocase(pName, "Main") == 0)
			return ColorRGBA(1.0f, 0.875f, 0.0f, 1.0f);
		if(str_comp_nocase(pName, "Brutal") == 0 || str_comp_nocase(pName, "Hard") == 0)
			return ColorRGBA(0.72f, 0.92f, 0.35f, 1.0f);
		if(str_comp_nocase(pName, "Insane") == 0 || str_comp_nocase(pName, "Ins") == 0)
			return ColorRGBA(0.35f, 0.60f, 1.0f, 1.0f);
		if(str_comp_nocase(pName, "Extreme") == 0 || str_comp_nocase(pName, "Ext") == 0)
			return ColorRGBA(0.95f, 0.97f, 1.0f, 1.0f);
		if(str_comp_nocase(pName, "Solo") == 0 || str_comp_nocase(pName, "Sol") == 0)
			return ColorRGBA(0.42f, 0.68f, 1.0f, 1.0f);
		if(str_comp_nocase(pName, "Mod") == 0)
			return ColorRGBA(0.55f, 0.90f, 0.72f, 1.0f);
		return ColorRGBA(0.95f, 0.97f, 1.0f, 1.0f);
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
	// Values of sg_settings_tab. They are saved in the config, so they do not
	// follow the order of the pages on the screen.
	enum
	{
		TAB_INPUTS = 0,
		TAB_BADGE,
		TAB_TWITCH,
		TAB_KOG,
		TAB_SCREEN,
		TAB_ALERTS,
		TAB_FOCUS,
		TAB_VOICE,
		TAB_CREDITS,
		TAB_ACHIEVEMENTS,
		TAB_TRANSLATE,
		TAB_REMOVED, // was practice
		TAB_ANTIPING,
		TAB_GORES,
		TAB_HUD,
		TAB_MUSIC,
		TAB_MAPSTATS,
		NUM_TABS,
	};

	struct SPage
	{
		const char *m_pIcon;
		const char *m_pName;
		const char *m_pDescription;
		void (CMenus::*m_pfnRender)(CUIRect &MainView);
	};
	// Indexed by the tab values above.
	const SPage aPages[NUM_TABS] = {
		{ICON_GAMEPAD, Localize("Inputs"), Localize("Input prediction. Higher values feel more responsive."), &CMenus::RenderSettingsSaguasInputs},
		{FontIcon::STAR, Localize("Badge"), Localize("Badge shown for players using this client."), &CMenus::RenderSettingsSaguasBadge},
		{FontIcon::VIDEO, "Twitch", Localize("Notifications from your channel's chat."), &CMenus::RenderSettingsSaguasTwitch},
		{ICON_TROPHY, "KoG", Localize("Player statistics and latest finishes."), &CMenus::RenderSettingsSaguasKog},
		{ICON_DISPLAY, Localize("Screen"), Localize("Screen ratio and performance. HUD and menus stay normal."), &CMenus::RenderSettingsSaguasScreen},
		{ICON_BELL, Localize("Alerts"), Localize("Notifications when the game is in the background."), &CMenus::RenderSettingsSaguasAlerts},
		{FontIcon::EYE_SLASH, Localize("Focus"), Localize("Hide distractions while playing."), &CMenus::RenderSettingsSaguasFocus},
		{ICON_MICROPHONE, Localize("Voice"), Localize("Talk with other SAGUAS Client users."), &CMenus::RenderSettingsSaguasVoice},
		{FontIcon::HEART, Localize("Credits"), Localize("Created by Saguadin."), &CMenus::RenderSettingsSaguasCredits},
		{ICON_MEDAL, Localize("Achievements"), Localize("Complete goals on KoG and receive roles on Discord."), &CMenus::RenderSettingsSaguasAchievements},
		{ICON_LANGUAGE, Localize("Translation"), Localize("Read and write the chat in other languages."), &CMenus::RenderSettingsSaguasTranslate},
		{nullptr, nullptr, nullptr, nullptr},
		{FontIcon::NETWORK_WIRED, "AntiPing", Localize("How the other tees are shown despite your ping."), &CMenus::RenderSettingsSaguasAntiPing},
		{FontIcon::FLAG_CHECKERED, "Gores", Localize("Help during a run: hammer, votes and finish line."), &CMenus::RenderSettingsSaguasGores},
		{FontIcon::LAYER_GROUP, "HUD", Localize("Information drawn on the screen while you play."), &CMenus::RenderSettingsSaguasHud},
		{FontIcon::MUSIC, Localize("Music"), Localize("Player on the screen and music shared with others."), &CMenus::RenderSettingsSaguasMusic},
		{FontIcon::MAP, Localize("Maps"), Localize("Your times, records and statistics on each map."), &CMenus::RenderSettingsSaguasMapStats},
	};
	const struct
	{
		const char *m_pIcon;
		const char *m_pName;
		std::vector<int> m_vTabs;
	} aCategories[] = {
		{ICON_GAMEPAD, Localize("Game"), {TAB_INPUTS, TAB_ANTIPING, TAB_GORES}},
		{ICON_DISPLAY, Localize("Appearance"), {TAB_HUD, TAB_SCREEN, TAB_FOCUS, TAB_BADGE}},
		{FontIcon::COMMENT, Localize("Community"), {TAB_VOICE, TAB_MUSIC, TAB_TRANSLATE, TAB_ALERTS, TAB_TWITCH}},
		{FontIcon::USER, Localize("Profile"), {TAB_ACHIEVEMENTS, TAB_KOG, TAB_MAPSTATS, TAB_CREDITS}},
	};
	constexpr int NumCategories = std::size(aCategories);

	if(g_Config.m_SgSettingsTab < 0 || g_Config.m_SgSettingsTab >= NUM_TABS || g_Config.m_SgSettingsTab == TAB_REMOVED)
		g_Config.m_SgSettingsTab = TAB_INPUTS;
	const auto CategoryOf = [&](int Tab) {
		for(int i = 0; i < NumCategories; i++)
			if(std::find(aCategories[i].m_vTabs.begin(), aCategories[i].m_vTabs.end(), Tab) != aCategories[i].m_vTabs.end())
				return i;
		return 0;
	};

	// Categories. Each one opens the page that was used last in it.
	CUIRect Row, Button;
	static int s_aLastTab[NumCategories] = {TAB_INPUTS, TAB_HUD, TAB_VOICE, TAB_ACHIEVEMENTS};
	static CButtonContainer s_aCategoryButtons[NumCategories];
	int Category = CategoryOf(g_Config.m_SgSettingsTab);
	MainView.HSplitTop(34.0f, &Row, &MainView);
	MenuStyle::PanelBorder(Row, MenuStyle::Panel, 9.0f);
	Row.Margin(3.0f, &Row);
	for(int i = 0; i < NumCategories; i++)
	{
		Row.VSplitLeft(Row.w / (NumCategories - i), &Button, &Row);
		Button.VMargin(1.0f, &Button);
		if(Ui()->DoButtonLogic(&s_aCategoryButtons[i], 0, &Button, BUTTONFLAG_LEFT) && i != Category)
		{
			g_Config.m_SgSettingsTab = s_aLastTab[i];
			Category = i;
		}
		const bool Selected = i == Category;
		const bool Hovered = Ui()->HotItem() == &s_aCategoryButtons[i];
		if(Selected || Hovered)
			Button.Draw(Selected ? MenuStyle::Accent : MenuStyle::TabHover, IGraphics::CORNER_ALL, 7.0f);
		const ColorRGBA Color = Selected || Hovered ? TextRender()->DefaultTextColor() : MenuStyle::TextSecondary;
		constexpr float IconWidth = 22.0f;
		CUIRect Icon, Label;
		const float LabelWidth = std::min(TextRender()->TextWidth(13.5f, aCategories[i].m_pName) + 2.0f, Button.w - IconWidth);
		Button.VMargin((Button.w - IconWidth - LabelWidth) / 2.0f, &Button);
		Button.VSplitLeft(IconWidth, &Icon, &Label);
		Icon.w -= 6.0f;
		MenuStyle::Icon(Ui(), TextRender(), Icon, aCategories[i].m_pIcon, 12.0f, Color);
		SaguasLabel(Ui(), TextRender(), Label, aCategories[i].m_pName, 13.5f, TEXTALIGN_ML, Color);
	}
	MainView.HSplitTop(8.0f, nullptr, &MainView);

	// Pages of the category
	static CButtonContainer s_aTabButtons[NUM_TABS];
	MainView.HSplitTop(28.0f, &Row, &MainView);
	CUIRect Line = Row;
	Line.y += Line.h - 1.0f;
	Line.h = 1.0f;
	Line.Draw(MenuStyle::Border, IGraphics::CORNER_NONE, 0.0f);
	for(const int Tab : aCategories[Category].m_vTabs)
	{
		constexpr float IconWidth = 20.0f;
		const float Width = std::min(TextRender()->TextWidth(12.5f, aPages[Tab].m_pName) + IconWidth + 26.0f, MainView.w / aCategories[Category].m_vTabs.size());
		Row.VSplitLeft(Width, &Button, &Row);
		if(Ui()->DoButtonLogic(&s_aTabButtons[Tab], 0, &Button, BUTTONFLAG_LEFT))
			g_Config.m_SgSettingsTab = Tab;
		const bool Selected = g_Config.m_SgSettingsTab == Tab;
		const bool Hovered = Ui()->HotItem() == &s_aTabButtons[Tab];
		if(Selected)
		{
			CUIRect Underline = Button;
			Underline.y += Underline.h - 2.0f;
			Underline.h = 2.0f;
			Underline.VMargin(8.0f, &Underline);
			Underline.Draw(MenuStyle::Link, IGraphics::CORNER_ALL, 1.0f);
		}
		else if(Hovered)
		{
			CUIRect Highlight;
			Button.Margin(vec2(2.0f, 3.0f), &Highlight);
			Highlight.Draw(MenuStyle::TabHover, IGraphics::CORNER_ALL, 6.0f);
		}
		CUIRect Icon, Label;
		Button.VMargin(12.0f, &Button);
		Button.VSplitLeft(IconWidth, &Icon, &Label);
		Icon.w -= 6.0f;
		const ColorRGBA Color = Selected || Hovered ? TextRender()->DefaultTextColor() : MenuStyle::TextMuted;
		MenuStyle::Icon(Ui(), TextRender(), Icon, aPages[Tab].m_pIcon, 10.5f, Selected ? MenuStyle::Link : Color);
		SaguasLabel(Ui(), TextRender(), Label, aPages[Tab].m_pName, 12.5f, TEXTALIGN_ML, Color);
	}
	s_aLastTab[Category] = g_Config.m_SgSettingsTab;

	const SPage &Page = aPages[g_Config.m_SgSettingsTab];
	MainView.HSplitTop(6.0f, nullptr, &MainView);
	MainView.HSplitTop(16.0f, &Row, &MainView);
	MainView.HSplitTop(6.0f, nullptr, &MainView);
	Row.VMargin(12.0f, &Row);
	SaguasLabel(Ui(), TextRender(), Row, Page.m_pDescription, 10.5f, TEXTALIGN_ML, MenuStyle::TextSecondary);

	if(g_Config.m_SgSettingsTab == TAB_KOG || g_Config.m_SgSettingsTab == TAB_MAPSTATS)
	{
		// These fill the page and scroll their own lists.
		(this->*Page.m_pfnRender)(MainView);
		return;
	}

	static CScrollRegion s_PageScroll;
	static int s_ScrolledTab = -1;
	if(s_ScrolledTab != g_Config.m_SgSettingsTab)
	{
		s_PageScroll.Reset();
		s_ScrolledTab = g_Config.m_SgSettingsTab;
	}
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 60.0f;
	ScrollParams.m_ScrollbarMargin = 2.0f;
	s_PageScroll.Begin(&MainView, &ScrollParams);
	CUIRect UsedRect = MainView;
	(this->*Page.m_pfnRender)(MainView);
	UsedRect.h = MainView.y - UsedRect.y - CARD_SPACING;
	s_PageScroll.AddRect(UsedRect);
	s_PageScroll.End();
}

void CMenus::RenderSettingsSaguasMapStats(CUIRect &MainView)
{
	// New runs are only listed after a refresh, so do one whenever the page is opened.
	static int64_t s_LastRender = 0;
	const int64_t Now = time_get();
	if(s_LastRender == 0 || Now - s_LastRender > time_freq())
	{
		m_MapStatsSelectedMapId = -1;
		m_MapStatsListPage = 0;
		m_MapStatsHistoryPage = 0;
		GameClient()->m_SaguasMapStats.RefreshSummaries();
	}
	s_LastRender = Now;

	CUIRect Card = SaguasCard(Ui(), TextRender(), &MainView, TALL_ROW_HEIGHT);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgMapStats, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Record your runs"), &g_Config.m_SgMapStats, true, Localize("Maps you already played stay here when this is off."));
	MenuStyle::PanelBorder(MainView, MenuStyle::Surface, CARD_ROUNDING);
	MainView.Margin(12.0f, &MainView);
	RenderSettingsMapStats(MainView);
}

void CMenus::RenderSettingsSaguasTranslate(CUIRect &MainView)
{
	static std::vector<const char *> s_vpLanguages;
	if(s_vpLanguages.empty())
		for(int i = 0; i < CSaguasTranslate::NumLanguages(); i++)
			s_vpLanguages.push_back(CSaguasTranslate::Languages()[i].m_pName);

	const bool Enabled = g_Config.m_SgTranslate != 0;
	const auto LanguageRow = [&](CUIRect Row, const char *pLabel, char *pCode, size_t CodeSize, CUi::SDropDownState &State) {
		CUIRect Field = SaguasFieldRow(Ui(), TextRender(), Row, pLabel, std::min(180.0f, Row.w * 0.5f));
		const int Current = std::max(0, CSaguasTranslate::FindLanguage(pCode));
		const int Selected = Ui()->DoDropDown(&Field, Current, s_vpLanguages.data(), (int)s_vpLanguages.size(), State);
		if(Selected != Current)
			str_copy(pCode, CSaguasTranslate::Languages()[Selected].m_pCode, CodeSize);
	};

	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT, Localize("Activation"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgTranslate, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Translate the chat"), &g_Config.m_SgTranslate, true, Localize("Commands starting with / are never translated."));

	static CUi::SDropDownState s_InState, s_OutState;
	static CScrollRegion s_InScroll, s_OutScroll;
	s_InState.m_SelectionPopupContext.m_pScrollRegion = &s_InScroll;
	s_OutState.m_SelectionPopupContext.m_pScrollRegion = &s_OutScroll;
	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT + ROW_HEIGHT, Localize("Received messages"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgTranslateIn, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Show a translation below messages"), &g_Config.m_SgTranslateIn, Enabled, Localize("Messages already in your language are not changed."));
	LanguageRow(SaguasRow(&Card), Localize("Translate to"), g_Config.m_SgTranslateInTarget, sizeof(g_Config.m_SgTranslateInTarget), s_InState);

	const bool Fallback = GameClient()->m_SaguasTranslate.UsingFallback();
	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), 18.0f + NOTE_HEIGHT, Localize("Service"));
	SaguasLabel(Ui(), TextRender(), SaguasRow(&Card, 18.0f), Fallback ? Localize("SAGUAS server") : "Google", 11.5f, TEXTALIGN_ML, Fallback ? MenuStyle::Warning : MenuStyle::Success);
	SaguasNote(Ui(), TextRender(), &Card, Fallback ? Localize("Google blocked your connection for a few minutes. Translation goes through the SAGUAS server.") : Localize("If Google blocks your connection, the SAGUAS server translates instead."));

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), TALL_ROW_HEIGHT + ROW_HEIGHT, Localize("Your messages"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgTranslateOut, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Translate before sending"), &g_Config.m_SgTranslateOut, Enabled, Localize("Others see the translation. You see what you wrote below it."));
	LanguageRow(SaguasRow(&Card), Localize("Send in"), g_Config.m_SgTranslateOutTarget, sizeof(g_Config.m_SgTranslateOutTarget), s_OutState);
	Columns.End();
}

void CMenus::RenderSettingsSaguasScreen(CUIRect &MainView)
{
	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), 2.0f * ROW_HEIGHT + 6.0f + SLIDER_HEIGHT, Localize("Ratio"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgScreenRatioMode, SaguasRow(&Card), Localize("Use a custom screen ratio"), &g_Config.m_SgScreenRatioMode);
	static constexpr struct
	{
		const char *m_pName;
		int m_Value;
	} s_aPresets[] = {{"5:4", 70}, {"4:3", 75}, {"16:10", 90}, {"16:9", 100}, {"21:9", 133}};
	constexpr int NumPresets = std::size(s_aPresets);
	static CButtonContainer s_aPresetButtons[NumPresets];
	CUIRect Row = SaguasRow(&Card);
	for(int i = 0; i < NumPresets; i++)
	{
		CUIRect Preset;
		Row.VSplitLeft(Row.w / (NumPresets - i), &Preset, &Row);
		Preset.Margin(1.0f, &Preset);
		const bool Selected = g_Config.m_SgScreenRatioMode != 0 && g_Config.m_SgScreenRatio == s_aPresets[i].m_Value;
		if(DoButton_TabAccent(&s_aPresetButtons[i], s_aPresets[i].m_pName, Selected, &Preset, SegmentCorners(i, NumPresets), 5.0f))
		{
			g_Config.m_SgScreenRatio = s_aPresets[i].m_Value;
			g_Config.m_SgScreenRatioMode = 1;
		}
	}
	Card.HSplitTop(6.0f, nullptr, &Card);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgScreenRatio, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Horizontal scale"), &g_Config.m_SgScreenRatio, 50, 200, "%", g_Config.m_SgScreenRatioMode != 0);

	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT, Localize("Fullscreen"));
	const int OldFullscreenNative = g_Config.m_SgFullscreenNative;
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFullscreenNative, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Use the monitor's resolution"), &g_Config.m_SgFullscreenNative, true, Localize("Resolution and Hz of the monitor. Makes Alt+Tab faster."));
	if(OldFullscreenNative != g_Config.m_SgFullscreenNative && g_Config.m_GfxFullscreen == 1)
	{
		// Leave fullscreen for a moment, switching directly between both kinds is unreliable on Windows
		const bool Borderless = g_Config.m_GfxBorderless != 0;
		Graphics()->SetWindowParams(3, false);
		Graphics()->SetWindowParams(1, Borderless);
	}

	const bool Performance = g_Config.m_SgPerformance != 0;
	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), TALL_ROW_HEIGHT + ROW_HEIGHT + (Performance ? TALL_ROW_HEIGHT : 0.0f), Localize("Performance"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgPerformance, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Turn off particles and effects"), &g_Config.m_SgPerformance, true, Localize("Smoke, blood, sparks, skid marks and damage numbers."));
	if(Performance)
		SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgPerformanceKeepExplosions, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Keep explosions"), &g_Config.m_SgPerformanceKeepExplosions, true, Localize("They show where a shot landed."));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_GfxHighDetail, SaguasRow(&Card), Localize("High graphics detail"), &g_Config.m_GfxHighDetail);
	Columns.End();
}

void CMenus::RenderSettingsSaguasHud(CUIRect &MainView)
{
	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT, Localize("Map progress"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgMapProgress, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Show how far you are from the finish"), &g_Config.m_SgMapProgress, true, Localize("A percentage at the side of the screen, above the eye."));

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), TALL_ROW_HEIGHT, Localize("Spectators"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgSpectatorNames, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Show who is watching you"), &g_Config.m_SgSpectatorNames, g_Config.m_ClShowhudSpectatorCount != 0, Localize("Names below the eye. A ? marks players who may be watching."));
	Columns.End();
}

void CMenus::RenderSettingsSaguasAlerts(CUIRect &MainView)
{
	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), 2.0f * ROW_HEIGHT, Localize("Events"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAlertUnfreeze, SaguasRow(&Card), Localize("Notify when unfreezing (background)"), &g_Config.m_SgAlertUnfreeze);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAlertMoved, SaguasRow(&Card), Localize("Notify when moved or the block changes (background)"), &g_Config.m_SgAlertMoved);

	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), 3.0f * ROW_HEIGHT, Localize("How to notify"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAlertSound, SaguasRow(&Card), Localize("Sound alert"), &g_Config.m_SgAlertSound);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAlertFlash, SaguasRow(&Card), Localize("Flash taskbar"), &g_Config.m_SgAlertFlash);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAlertDesktop, SaguasRow(&Card), Localize("Desktop notification"), &g_Config.m_SgAlertDesktop);

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), TALL_ROW_HEIGHT, Localize("SAGUAS messages"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgMessages, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Show SAGUAS messages in the chat"), &g_Config.m_SgMessages, true, Localize("News of the client. Only you see them, not the server."));

	const bool AutoReply = g_Config.m_SgAfkAutoReply != 0;
	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), 2.0f * ROW_HEIGHT + (AutoReply ? ROW_HEIGHT + SLIDER_HEIGHT : 0.0f), Localize("AFK and return"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAfkNotifyOnReturn, SaguasRow(&Card), Localize("Notify in chat when returning if someone tagged you"), &g_Config.m_SgAfkNotifyOnReturn);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAfkAutoReply, SaguasRow(&Card), Localize("Auto-responder when tagged while tabbed out (AFK)"), &g_Config.m_SgAfkAutoReply);
	if(AutoReply)
	{
		const CUIRect Row = SaguasRow(&Card);
		const CUIRect Input = SaguasFieldRow(Ui(), TextRender(), Row, Localize("AFK message"), Row.w * 0.65f);
		static CLineInput s_AfkMsgInput;
		s_AfkMsgInput.SetBuffer(g_Config.m_SgAfkAutoReplyMsg, sizeof(g_Config.m_SgAfkAutoReplyMsg));
		s_AfkMsgInput.SetEmptyText(Localize("AFK message"));
		Ui()->DoEditBox(&s_AfkMsgInput, &Input, 12.0f, IGraphics::CORNER_ALL);
		SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgAfkAutoReplyCooldown, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Cooldown per player"), &g_Config.m_SgAfkAutoReplyCooldown, 5, 120, "s");
	}
	Columns.End();
}

void CMenus::RenderSettingsSaguasInputs(CUIRect &MainView)
{
	static CButtonContainer s_aModeButtons[SG_INPUTS_LENGTH];
	static const char *s_apModeNames[SG_INPUTS_LENGTH] = {"Off", "Input Saguas", "SG1", "SG2", "SG3"};

	CUIRect Card = SaguasCard(Ui(), TextRender(), &MainView, ROW_HEIGHT, Localize("Mode"));
	CUIRect Row = SaguasRow(&Card);
	for(int i = 0; i < SG_INPUTS_LENGTH; i++)
	{
		CUIRect ModeButton;
		Row.VSplitLeft(Row.w / (SG_INPUTS_LENGTH - i), &ModeButton, &Row);
		ModeButton.Margin(1.0f, &ModeButton);
		if(DoButton_TabAccent(&s_aModeButtons[i], i == 0 ? Localize("Off") : s_apModeNames[i], g_Config.m_SgInputs == i, &ModeButton, SegmentCorners(i, SG_INPUTS_LENGTH), 5.0f))
		{
			g_Config.m_SgInputs = i;
			DefaultModeAmount(i);
		}
	}

	const int Mode = g_Config.m_SgInputs;
	int *pAmount = ModeAmount(Mode);
	int *pOthers = ModeOthers(Mode);
	int *pOthersAmount = ModeOthersAmount(Mode);
	int *pInterpolation = ModeInterpolation(Mode);
	int *pAdaptiveJitter = ModeAdaptiveJitter(Mode);
	int *pCollisionClamp = ModeCollisionClamp(Mode);
	if(pAmount == nullptr)
	{
		Card = SaguasCard(Ui(), TextRender(), &MainView, ROW_HEIGHT);
		SaguasLabel(Ui(), TextRender(), SaguasRow(&Card), Localize("Choose a mode to adjust the prediction."), 11.5f, TEXTALIGN_ML, MenuStyle::TextMuted);
		return;
	}

	CSaguasColumns Columns(&MainView);
	const float ExtraHeight = Mode == SG_INPUTS_ACLIENT ? SLIDER_HEIGHT : 2.0f * ROW_HEIGHT;
	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), SLIDER_HEIGHT + ExtraHeight + ROW_HEIGHT + NOTE_HEIGHT, Localize("Your tee"));
	SaguasSliderRow(Ui(), TextRender(), pAmount, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Prediction offset (0.01 ticks)"), pAmount, 0, 1000);
	if(Mode == SG_INPUTS_ACLIENT)
		SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgAclientInputLatencyComp, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Latency compensation"), &g_Config.m_SgAclientInputLatencyComp, 0, 50, "%");
	if(pAdaptiveJitter)
		SaguasToggleRow(Ui(), TextRender(), pAdaptiveJitter, SaguasRow(&Card), Localize("Follow the ping variation"), pAdaptiveJitter);
	if(pCollisionClamp)
		SaguasToggleRow(Ui(), TextRender(), pCollisionClamp, SaguasRow(&Card), Localize("Stop the tee at walls"), pCollisionClamp);

	const CUIRect InterpolationRow = SaguasRow(&Card);
	CUIRect Segments = SaguasFieldRow(Ui(), TextRender(), InterpolationRow, Localize("Interpolation"), InterpolationRow.w * 0.6f);
	static CButtonContainer s_aInterpolationButtons[3];
	static const char *s_apInterpolationNames[3] = {"Linear", "Cubic", "Smooth"};
	static const char *s_apAxv3InterpolationNames[3] = {"Monotone", "Cubic", "Smooth"};
	for(int i = 0; i < 3; i++)
	{
		CUIRect Button;
		Segments.VSplitLeft(Segments.w / (3 - i), &Button, &Segments);
		Button.Margin(1.0f, &Button);
		const char *pName = Mode == SG_INPUTS_AXV3 ? s_apAxv3InterpolationNames[i] : s_apInterpolationNames[i];
		if(DoButton_TabAccent(&s_aInterpolationButtons[i], Localize(pName), *pInterpolation == i + 1, &Button, SegmentCorners(i, 3), 5.0f))
			*pInterpolation = i + 1;
	}
	SaguasNote(Ui(), TextRender(), &Card, Localize("Re-predicting on key press removes the input delay."));

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), ROW_HEIGHT + SLIDER_HEIGHT, Localize("Other tees"));
	SaguasToggleRow(Ui(), TextRender(), pOthers, SaguasRow(&Card), Localize("Predict other tees"), pOthers);
	SaguasSliderRow(Ui(), TextRender(), pOthersAmount, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Offset for other tees (0.01 ticks)"), pOthersAmount, 0, 1000, "", *pOthers != 0);
	Columns.End();
}

void CMenus::RenderSettingsSaguasAntiPing(CUIRect &MainView)
{
	const bool AntiPing = g_Config.m_ClAntiPing != 0;
	const bool Improved = AntiPing && g_Config.m_SgAntiPingImproved != 0;
	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), ROW_HEIGHT + TALL_ROW_HEIGHT + (Improved ? SLIDER_HEIGHT + NOTE_HEIGHT : 0.0f), "AntiPing");
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClAntiPing, SaguasRow(&Card), Localize("Predict where the other tees are"), &g_Config.m_ClAntiPing);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAntiPingImproved, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Hide the jumps of a wrong prediction"), &g_Config.m_SgAntiPingImproved, AntiPing, Localize("The other tees slide to the right place instead of jumping there."));
	if(Improved)
	{
		SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgAntiPingImprovedTime, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Time to slide"), &g_Config.m_SgAntiPingImprovedTime, 10, 200, " ms");
		SaguasNote(Ui(), TextRender(), &Card, Localize("More is smoother, less is more exact."));
	}

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), 2.0f * TALL_ROW_HEIGHT, Localize("While you are frozen"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFreezeRealSelf, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Show your real position"), &g_Config.m_SgFreezeRealSelf, true, Localize("No prediction until just before you can move again."));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFreezeRealOthers, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Show the real position of the others"), &g_Config.m_SgFreezeRealOthers, AntiPing, Localize("Pauses AntiPing while you cannot move."));
	Columns.End();
}

void CMenus::RenderSettingsSaguasGores(CUIRect &MainView)
{
	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT, Localize("Hammer"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgGores, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Hit with the hammer while holding the gun"), &g_Config.m_SgGores, true, Localize("Clicking hits with the hammer. The hook brings the gun back."));

	const bool FinishName = g_Config.m_SgFinishName != 0;
	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT + (FinishName ? ROW_HEIGHT + SLIDER_HEIGHT : 0.0f), Localize("Finish line"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFinishName, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Change name near the finish"), &g_Config.m_SgFinishName, true, Localize("The old name comes back once you are far from the finish again."));
	if(FinishName)
	{
		const CUIRect Row = SaguasRow(&Card);
		const CUIRect Input = SaguasFieldRow(Ui(), TextRender(), Row, Localize("Name"), Row.w * 0.5f);
		static CLineInput s_FinishNameInput;
		s_FinishNameInput.SetBuffer(g_Config.m_SgFinishNameText, sizeof(g_Config.m_SgFinishNameText));
		s_FinishNameInput.SetEmptyText(Localize("Name"));
		Ui()->DoEditBox(&s_FinishNameInput, &Input, 12.0f, IGraphics::CORNER_ALL);
		SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgFinishNameDistance, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Distance"), &g_Config.m_SgFinishNameDistance, 3, 120, Localize(" tiles"));
	}

	const bool AutoVote = g_Config.m_SgAutoVoteNoMap != 0;
	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), TALL_ROW_HEIGHT + (AutoVote ? 2.0f * SLIDER_HEIGHT : 0.0f), Localize("Votes"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAutoVoteNoMap, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Vote no on map changes during a run"), &g_Config.m_SgAutoVoteNoMap, true, Localize("Votes about players are never answered for you."));
	if(AutoVote)
	{
		SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgAutoVoteNoMapProgress, SaguasRow(&Card, SLIDER_HEIGHT), Localize("From this part of the map on"), &g_Config.m_SgAutoVoteNoMapProgress, 5, 100, "%");
		SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgAutoVoteNoMapTime, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Or after this time"), &g_Config.m_SgAutoVoteNoMapTime, 10, 1800, "s");
	}
	Columns.End();
}

void CMenus::RenderSettingsSaguasMusic(CUIRect &MainView)
{
	const bool Player = g_Config.m_SgMediaPlayer != 0;
	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT + SLIDER_HEIGHT, Localize("Music player"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgMediaPlayer, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Show the music player"), &g_Config.m_SgMediaPlayer, true, Localize("Open the chat in a game to see the whole player."));
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgMediaPlayerScale, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Size"), &g_Config.m_SgMediaPlayerScale, 50, 150, "%", Player);

	const bool Online = g_Config.m_SgPresence != 0;
	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), SLIDER_HEIGHT + NOTE_HEIGHT, Localize("Shared music"));
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgMusicVolume, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Volume of the music of others"), &g_Config.m_SgMusicVolume, 0, 100, "%", Player && Online);
	SaguasNote(Ui(), TextRender(), &Card, Online ? Localize("Share your music or listen to others in the list below the player.") : Localize("To share music, turn on the SAGUAS players option in the Badge tab."), Online ? MenuStyle::TextMuted : MenuStyle::Warning);
	Columns.End();
}

void CMenus::RenderSettingsSaguasBadge(CUIRect &MainView)
{
	CUIRect PreviewCard;
	MainView.HSplitTop(100.0f, &PreviewCard, &MainView);
	MainView.HSplitTop(CARD_SPACING, nullptr, &MainView);
	MenuStyle::PanelBorder(PreviewCard, MenuStyle::Surface, CARD_ROUNDING);

	CSaguasColumns Columns(&MainView);
	const bool ScoreboardBadgeOn = g_Config.m_ClSaguasBadgeScoreboard != 0;
	const bool NamePlateBadgeOn = g_Config.m_ClSaguasBadge && g_Config.m_ClSaguasBadgeNameplate;
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), 4.0f * ROW_HEIGHT, Localize("Where to show"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeScoreboard, SaguasRow(&Card), Localize("Show badges in the scoreboard"), &g_Config.m_ClSaguasBadgeScoreboard);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplate, SaguasRow(&Card), Localize("Show badges in name plates"), &g_Config.m_ClSaguasBadgeNameplate);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeAboveSelf, SaguasRow(&Card), Localize("Show your badge above yourself"), &g_Config.m_ClSaguasBadgeAboveSelf, NamePlateBadgeOn);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplateDynamic, SaguasRow(&Card), Localize("Dynamic badge position"), &g_Config.m_ClSaguasBadgeNameplateDynamic, NamePlateBadgeOn);

	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT, Localize("SAGUAS players"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgPresence, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Show Saguas users per server in the server browser"), &g_Config.m_SgPresence, true, Localize("You appear to them as well. Needed to share music."));

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), 4.0f * SLIDER_HEIGHT, Localize("Size and position"));
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeScoreboardSize, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Scoreboard badge size"), &g_Config.m_ClSaguasBadgeScoreboardSize, -50, 100, "", ScoreboardBadgeOn);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplateSize, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Name plate badge size"), &g_Config.m_ClSaguasBadgeNameplateSize, -50, 100, "", NamePlateBadgeOn);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplateOffsetX, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Horizontal badge offset"), &g_Config.m_ClSaguasBadgeNameplateOffsetX, -400, 400, "", NamePlateBadgeOn);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_ClSaguasBadgeNameplateOffsetY, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Vertical badge offset"), &g_Config.m_ClSaguasBadgeNameplateOffsetY, -400, 400, "", NamePlateBadgeOn);
	Columns.End();

	GameClient()->m_NamePlates.RenderNamePlatePreview(vec2(PreviewCard.x + PreviewCard.w / 2.0f, PreviewCard.y + PreviewCard.h / 2.0f - 10.0f), 0, true);
}

void CMenus::RenderSettingsSaguasTwitch(CUIRect &MainView)
{
	CSaguasTwitch &Twitch = GameClient()->m_SaguasTwitch;

	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), 36.0f + 8.0f + ROW_HEIGHT, Localize("Connection"));
	CUIRect Status = SaguasRow(&Card, 36.0f);
	CUIRect Avatar, Action;
	Status.VSplitLeft(36.0f, &Avatar, &Status);
	Status.VSplitLeft(10.0f, nullptr, &Status);
	Status.VSplitRight(108.0f, &Status, &Action);
	Status.VSplitRight(8.0f, &Status, nullptr);
	Action.HMargin(6.0f, &Action);

	Avatar.Draw(MenuStyle::SurfaceElevated, IGraphics::CORNER_ALL, 6.0f);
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
		MenuStyle::Icon(Ui(), TextRender(), Avatar, FontIcon::VIDEO, 15.0f, MenuStyle::TextSecondary);
	}

	Ui()->DoLabel(&Status, Twitch.StatusText(), 13.0f, TEXTALIGN_ML);

	const bool OfferDisconnect = Twitch.IsBusy() && Twitch.MatchesChannel(g_Config.m_SgTwitchChannel);
	static CButtonContainer s_TwitchButton;
	if(DoButton_Menu(&s_TwitchButton, OfferDisconnect ? Localize("Disconnect") : Localize("Connect"), 0, &Action, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.3f, OfferDisconnect ? MenuStyle::SurfaceElevated : MenuStyle::Accent))
	{
		if(OfferDisconnect)
		{
			Twitch.Disconnect();
		}
		else if(Twitch.Connect(g_Config.m_SgTwitchChannel))
		{
			str_copy(g_Config.m_SgTwitchChannel, Twitch.Channel(), sizeof(g_Config.m_SgTwitchChannel));
		}
	}

	Card.HSplitTop(8.0f, nullptr, &Card);
	static CLineInput s_TwitchChannelInput;
	s_TwitchChannelInput.SetBuffer(g_Config.m_SgTwitchChannel, sizeof(g_Config.m_SgTwitchChannel));
	s_TwitchChannelInput.SetEmptyText(Localize("channel name or URL"));
	const CUIRect ChannelRow = SaguasRow(&Card);
	const CUIRect ChannelInput = SaguasFieldRow(Ui(), TextRender(), ChannelRow, Localize("Channel"), ChannelRow.w * 0.65f);
	const bool TwitchInputWasActive = CLineInput::GetActiveInput() == &s_TwitchChannelInput;
	Ui()->DoEditBox(&s_TwitchChannelInput, &ChannelInput, 12.0f, IGraphics::CORNER_ALL);
	const bool TwitchInputActive = CLineInput::GetActiveInput() == &s_TwitchChannelInput;
	if(TwitchInputWasActive && !TwitchInputActive && !Twitch.MatchesChannel(g_Config.m_SgTwitchChannel) && Twitch.IsValidChannel(g_Config.m_SgTwitchChannel))
	{
		if(Twitch.Connect(g_Config.m_SgTwitchChannel))
			str_copy(g_Config.m_SgTwitchChannel, Twitch.Channel(), sizeof(g_Config.m_SgTwitchChannel));
	}

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), ROW_HEIGHT + SLIDER_HEIGHT, Localize("Notifications"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgTwitchSound, SaguasRow(&Card), Localize("Notification sound"), &g_Config.m_SgTwitchSound);
	CUIRect Volume = SaguasRow(&Card, SLIDER_HEIGHT);
	CUIRect Test;
	Volume.VSplitRight(72.0f, &Volume, &Test);
	Volume.VSplitRight(14.0f, &Volume, nullptr);
	Test.HMargin(6.0f, &Test);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgTwitchSoundVolume, Volume, Localize("Volume"), &g_Config.m_SgTwitchSoundVolume, 0, 100, "%");
	static CButtonContainer s_TestSoundButton;
	if(DoButton_Menu(&s_TestSoundButton, Localize("Test"), 0, &Test, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.3f, MenuStyle::SurfaceElevated))
		Twitch.PlayTestSound();

	CSaguasLive &Live = GameClient()->m_SaguasLive;
	const bool HasChannel = Twitch.Channel()[0] != '\0';
	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT + ROW_HEIGHT + SLIDER_HEIGHT + NOTE_HEIGHT + ROW_HEIGHT, Localize("Promote your stream"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgLive, SaguasRow(&Card, TALL_ROW_HEIGHT), Localize("Announce in the public chat"), &g_Config.m_SgLive, HasChannel, Localize("Only while your channel is live."));
	static CLineInput s_LiveMessageInput;
	s_LiveMessageInput.SetBuffer(g_Config.m_SgLiveMessage, sizeof(g_Config.m_SgLiveMessage));
	s_LiveMessageInput.SetEmptyText(Localize("I am live on Twitch!"));
	const CUIRect MessageRow = SaguasRow(&Card);
	const CUIRect MessageInput = SaguasFieldRow(Ui(), TextRender(), MessageRow, Localize("Message"), MessageRow.w * 0.65f);
	Ui()->DoEditBox(&s_LiveMessageInput, &MessageInput, 12.0f, IGraphics::CORNER_ALL);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgLiveInterval, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Repeat every"), &g_Config.m_SgLiveInterval, 10, 60, " min", g_Config.m_SgLive != 0);
	char aPreview[256];
	Live.Message(aPreview, sizeof(aPreview));
	SaguasNote(Ui(), TextRender(), &Card, HasChannel ? aPreview : Localize("Enter your channel above first."));
	CUIRect LiveState = SaguasRow(&Card), SendNow;
	LiveState.VSplitRight(108.0f, &LiveState, &SendNow);
	const char *pLiveState = "";
	if(g_Config.m_SgLive != 0 && HasChannel)
		pLiveState = Live.State() == CSaguasLive::EState::LIVE ? Localize("You are live") : (Live.State() == CSaguasLive::EState::OFFLINE ? Localize("Channel offline") : Localize("Checked when you join a server"));
	Ui()->DoLabel(&LiveState, pLiveState, 11.0f, TEXTALIGN_ML);
	static CButtonContainer s_SendLiveButton;
	const bool CanSend = Live.CanSendNow();
	if(DoButton_Menu(&s_SendLiveButton, Localize("Send now"), 0, &SendNow, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.3f, CanSend ? MenuStyle::Accent : MenuStyle::SurfaceElevated) && CanSend)
		Live.SendNow();
	Columns.End();
}

void CMenus::RenderSettingsSaguasKog(CUIRect &MainView)
{
	CSaguasKog &Kog = GameClient()->m_SaguasKog;
	const float Rounding = 4.0f;

	// ---------- Row 1: reload and web links ----------
	CUIRect Toolbar, LeftGroup, RightGroup, Button;
	MainView.HSplitTop(24.0f, &Toolbar, &MainView);
	Toolbar.VSplitRight(152.0f, &LeftGroup, &RightGroup);

	static CButtonContainer s_RefreshButton;
	static CButtonContainer s_DDNetWebButton;
	static CButtonContainer s_KoGWebButton;

	LeftGroup.VSplitLeft(88.0f, &Button, &LeftGroup);
	if(DoButton_Menu(&s_RefreshButton, Localize("Reload"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, MenuStyle::SurfaceElevated))
		Kog.Refresh();

	const char *pWebName = Kog.Profile().m_Valid ? Kog.Profile().m_aName : (g_Config.m_SgKogPlayer[0] != '\0' ? g_Config.m_SgKogPlayer : Client()->PlayerName());

	RightGroup.VSplitRight(66.0f, &RightGroup, &Button);
	if(DoButton_Menu(&s_KoGWebButton, "KoG.tw", 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, MenuStyle::SurfaceElevated))
	{
		char aEscaped[256];
		SaguasUrlEncode(pWebName, aEscaped, sizeof(aEscaped));
		char aUrl[512];
		str_format(aUrl, sizeof(aUrl), "https://kog.tw/#p=players&player=%s", aEscaped);
		Client()->ViewLink(aUrl);
	}
	RightGroup.VSplitRight(4.0f, &RightGroup, nullptr);
	RightGroup.VSplitRight(78.0f, &RightGroup, &Button);
	if(DoButton_Menu(&s_DDNetWebButton, "DDNet.org", 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, MenuStyle::SurfaceElevated))
	{
		char aEscaped[256];
		SaguasUrlEncode(pWebName, aEscaped, sizeof(aEscaped));
		char aUrl[512];
		str_format(aUrl, sizeof(aUrl), "https://ddnet.org/players/%s", aEscaped);
		Client()->ViewLink(aUrl);
	}

	// ---------- Row 2: search ----------
	MainView.HSplitTop(4.0f, nullptr, &MainView);

	static CLineInput s_KogPlayerInput;
	static CButtonContainer s_SearchButton;
	static CButtonContainer s_MyProfileButton;

	CUIRect Row2;
	MainView.HSplitTop(24.0f, &Row2, &MainView);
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
		if(DoButton_Menu(&s_MyProfileButton, Localize("My profile"), 0, &ButtonArea, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.22f, MenuStyle::SurfaceElevated))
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
		if(Kog.Status() == CSaguasKog::EStatus::DONE)
			SaguasLabel(Ui(), TextRender(), Row2, Localize("Data from kog.tw"), 10.5f, TEXTALIGN_MR, MenuStyle::TextMuted);
	}

	// ---------- Individual profile view ----------
	const CSaguasKog::SProfile &Prof = Kog.Profile();
	if(Kog.Status() != CSaguasKog::EStatus::DONE || !Prof.m_Valid)
	{
		MainView.HSplitTop(5.0f, nullptr, &MainView);
		CUIRect Empty;
		MainView.HSplitTop(120.0f, &Empty, &MainView);
		MenuStyle::PanelBorder(Empty, MenuStyle::Surface, 6.0f);
		const CSaguasKog::EStatus Status = Kog.Status();
		if(Status == CSaguasKog::EStatus::LOADING)
			SaguasLabel(Ui(), TextRender(), Empty, Kog.StatusText(), 12.0f, TEXTALIGN_MC, MenuStyle::TextSecondary);
		else if(Status == CSaguasKog::EStatus::NOT_FOUND || Status == CSaguasKog::EStatus::ERROR || Status == CSaguasKog::EStatus::EMPTY)
			SaguasLabel(Ui(), TextRender(), Empty, Kog.StatusText(), 12.0f, TEXTALIGN_MC, MenuStyle::Danger);
		else
			SaguasLabel(Ui(), TextRender(), Empty, Localize("Enter a player name and press Search, or use My profile."), 12.0f, TEXTALIGN_MC, MenuStyle::TextMuted);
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
	TextRender()->TextColor(MenuStyle::Warning);
	{
		SLabelProperties NameProps;
		NameProps.m_MaxWidth = CardLeft.w;
		NameProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&CardLeft, Prof.m_aName, 15.0f, TEXTALIGN_ML, NameProps);
	}
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	if(Prof.m_Rank > 0)
		str_format(aBuf, sizeof(aBuf), "%s: %d  |  %s: #%d", Localize("Points"), Prof.m_Points, Localize("Rank"), Prof.m_Rank);
	else
		str_format(aBuf, sizeof(aBuf), "%s: %d", Localize("Points"), Prof.m_Points);
	{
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
	}

	const int64_t Hours = Prof.m_TimeWasted / 3600;
	const int Mins = (int)((Prof.m_TimeWasted % 3600) / 60);
	str_format(aBuf, sizeof(aBuf), "%s: %dh %02dm", Localize("Time"), (int)Hours, Mins);
	{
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
	MenuStyle::PanelBorder(LeftCol, MenuStyle::Surface, 6.0f);
	MenuStyle::PanelBorder(RightCol, MenuStyle::Surface, 6.0f);
	LeftCol.Margin(3.0f, &LeftCol);
	RightCol.Margin(3.0f, &RightCol);

	CUIRect LeftHeader, LeftList;
	LeftCol.HSplitTop(20.0f, &LeftHeader, &LeftList);
	LeftList.HSplitTop(2.0f, nullptr, &LeftList);
	LeftHeader.Draw(MenuStyle::SurfaceElevated, IGraphics::CORNER_ALL, 3.0f);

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
		const float RowH = 24.0f;
		for(int i = 0; i < Prof.m_NumCategories; i++)
		{
			const CSaguasKog::SCategory &Cat = Prof.m_aCategories[i];
			CUIRect ItemRect;
			LeftList.HSplitTop(RowH, &ItemRect, &LeftList);
			LeftList.HSplitTop(2.0f, nullptr, &LeftList);
			if(!s_KogCatScroll.AddRect(ItemRect))
				continue;
			ItemRect.Draw(MenuStyle::RowAlt, IGraphics::CORNER_ALL, 3.0f);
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
			BarArea.Draw(MenuStyle::TextMuted.WithMultipliedAlpha(0.35f), IGraphics::CORNER_ALL, 2.0f);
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
				ItemRect.Draw(MenuStyle::RowAlt, IGraphics::CORNER_ALL, 3.0f);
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
	RightHeader.Draw(MenuStyle::SurfaceElevated, IGraphics::CORNER_ALL, 3.0f);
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
			ItemRect.Draw(MenuStyle::RowAlt, IGraphics::CORNER_ALL, 3.0f);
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
			char aCount[24];
			str_format(aCount, sizeof(aCount), "x%d", Fin.m_Count);
			TextRender()->TextColor(MenuStyle::Warning);
			Ui()->DoLabel(&TypeCol, aCount, 10.0f, TEXTALIGN_MC);
			char aTime[32];
			SaguasFormatTime(Fin.m_Time, aTime, sizeof(aTime));
			TextRender()->TextColor(MenuStyle::Success);
			Ui()->DoLabel(&TimeCol, aTime, 10.5f, TEXTALIGN_MR);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}
	s_KogFinishScroll.End();
}

void CMenus::RenderSettingsSaguasFocus(CUIRect &MainView)
{
	CSaguasColumns Columns(&MainView);
	CUIRect Card = SaguasCard(Ui(), TextRender(), Columns.Left(), 2.0f * ROW_HEIGHT, Localize("Activation"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusActive, SaguasRow(&Card), Localize("Enable Focus Mode"), &g_Config.m_SgFocusActive);
	static CButtonContainer s_FocusKeyButton;
	static CButtonContainer s_FocusKeyClearButton;
	SaguasKeyRow(Ui(), TextRender(), GameClient()->m_KeyBinder, &s_FocusKeyButton, &s_FocusKeyClearButton, SaguasRow(&Card), Localize("Focus Mode key"), &g_Config.m_SgFocusKey, &g_Config.m_SgFocusKeyModifier);

	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), ROW_HEIGHT + NOTE_HEIGHT, Localize("Chat"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusAutoReply, SaguasRow(&Card), Localize("Auto-reply if mentioned while chat is hidden"), &g_Config.m_SgFocusAutoReply);
	SaguasNote(Ui(), TextRender(), &Card, Localize("Focus auto-reply uses the AFK message configured in the Alerts tab."));

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), 7.0f * ROW_HEIGHT, Localize("What to hide"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusHideHud, SaguasRow(&Card), Localize("Hide full HUD"), &g_Config.m_SgFocusHideHud);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusHideChat, SaguasRow(&Card), Localize("Hide chat"), &g_Config.m_SgFocusHideChat);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusHideNameplates, SaguasRow(&Card), Localize("Hide names (name plates)"), &g_Config.m_SgFocusHideNameplates);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusHideScoreboard, SaguasRow(&Card), Localize("Hide scoreboard (Tab)"), &g_Config.m_SgFocusHideScoreboard);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusHideMedia, SaguasRow(&Card), Localize("Hide music player"), &g_Config.m_SgFocusHideMedia);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusHideEffects, SaguasRow(&Card), Localize("Hide visual effects (particles and trails)"), &g_Config.m_SgFocusHideEffects);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgFocusHideSecondary, SaguasRow(&Card), Localize("Hide secondary UI (killfeed, broadcasts, overlays)"), &g_Config.m_SgFocusHideSecondary);
	Columns.End();
}

void CMenus::RenderSettingsSaguasCredits(CUIRect &MainView)
{
	CUIRect Card, Info, SkinArea, Line;

	MainView.HSplitTop(136.0f, &Card, &MainView);
	MenuStyle::PanelBorder(Card, MenuStyle::Surface, CARD_ROUNDING);
	Card.VSplitLeft(136.0f, &SkinArea, &Info);

	const CSkin *pSkin = GameClient()->m_Skins.Find(g_Config.m_ClPlayerSkin);
	CTeeRenderInfo SkinInfo;
	SkinInfo.Apply(pSkin);
	SkinInfo.ApplyColors(g_Config.m_ClPlayerUseCustomColor, g_Config.m_ClPlayerColorBody, g_Config.m_ClPlayerColorFeet);
	SkinInfo.m_Size = 96.0f;

	vec2 OffsetToMid;
	CRenderTools::GetRenderTeeOffsetToRenderedTee(CAnimState::GetIdle(), &SkinInfo, OffsetToMid);
	const vec2 TeeRenderPos = vec2(SkinArea.x + SkinArea.w / 2.0f, SkinArea.y + SkinArea.h / 2.0f + OffsetToMid.y);
	RenderTools()->RenderTee(CAnimState::GetIdle(), &SkinInfo, EMOTE_NORMAL, vec2(0.0f, 1.0f), TeeRenderPos);

	Info.Margin(18.0f, &Info);
	Info.HSplitTop(14.0f, &Line, &Info);
	SaguasLabel(Ui(), TextRender(), Line, Localize("Creator"), 10.0f, TEXTALIGN_ML, MenuStyle::TextMuted);
	Info.HSplitTop(24.0f, &Line, &Info);
	SaguasLabel(Ui(), TextRender(), Line, "Saguadin", 20.0f, TEXTALIGN_ML, MenuStyle::Link);
	Info.HSplitTop(16.0f, &Line, &Info);
	SaguasLabel(Ui(), TextRender(), Line, "SAGUAS Client " SAGUAS_VERSION, 10.5f, TEXTALIGN_ML, MenuStyle::TextSecondary);
	Info.HSplitTop(10.0f, nullptr, &Info);
	Info.HSplitTop(14.0f, &Line, &Info);
	SaguasLabel(Ui(), TextRender(), Line, Localize("Your current skin"), 10.0f, TEXTALIGN_ML, MenuStyle::TextMuted);
	Info.HSplitTop(18.0f, &Line, &Info);
	SaguasLabel(Ui(), TextRender(), Line, pSkin->GetName(), 12.5f, TEXTALIGN_ML, TextRender()->DefaultTextColor());

	MainView.HSplitTop(CARD_SPACING, nullptr, &MainView);
	CSaguasColumns Columns(&MainView);
	CUIRect Update = SaguasCard(Ui(), TextRender(), Columns.Left(), TALL_ROW_HEIGHT, Localize("Updates"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgAutoUpdate, SaguasRow(&Update, TALL_ROW_HEIGHT), Localize("Update the client by itself"), &g_Config.m_SgAutoUpdate, true, Localize("Downloads in the menu, ready on the next start."));
	Columns.End();

	MainView.HSplitTop(16.0f, &Line, &MainView);
	SaguasLabel(Ui(), TextRender(), Line, Localize("Thanks for playing with SAGUAS Client."), 10.5f, TEXTALIGN_ML, MenuStyle::TextMuted);
}

void CMenus::RenderSettingsSaguasVoice(CUIRect &MainView)
{
	CSaguasVoice &Voice = GameClient()->m_SaguasVoice;
	CUIRect Card;

	// Status card
	MainView.HSplitTop(50.0f, &Card, &MainView);
	MainView.HSplitTop(CARD_SPACING, nullptr, &MainView);
	MenuStyle::PanelBorder(Card, MenuStyle::Surface, CARD_ROUNDING);
	Card.VMargin(14.0f, &Card);
	Card.HMargin(7.0f, &Card);

	CUIRect StatusLine, DetailLine;
	Card.HSplitTop(18.0f, &StatusLine, &Card);
	Card.HSplitTop(2.0f, nullptr, &Card);
	Card.HSplitTop(16.0f, &DetailLine, &Card);

	const CSaguasVoice::EStatus Status = Voice.Status();
	const char *pStatusText;
	ColorRGBA StatusColor;
	switch(Status)
	{
	case CSaguasVoice::EStatus::CONNECTED:
		pStatusText = Localize("Connected");
		StatusColor = MenuStyle::Success;
		break;
	case CSaguasVoice::EStatus::CONNECTING:
		pStatusText = Localize("Connecting...");
		StatusColor = MenuStyle::Warning;
		break;
	case CSaguasVoice::EStatus::NO_ROOM:
		pStatusText = Localize("Set a room");
		StatusColor = MenuStyle::Warning;
		break;
	case CSaguasVoice::EStatus::DISABLED:
	default:
		pStatusText = Localize("Voice off");
		StatusColor = MenuStyle::TextMuted;
		break;
	}
	{
		char aStatus[160];
		if(Status == CSaguasVoice::EStatus::CONNECTED && Voice.RoomName()[0] != '\0')
			str_format(aStatus, sizeof(aStatus), "%s: %s - %s: %s", Localize("Status"), pStatusText, Localize("room"), Voice.RoomName());
		else
			str_format(aStatus, sizeof(aStatus), "%s: %s", Localize("Status"), pStatusText);
		TextRender()->TextColor(StatusColor);
		Ui()->DoLabel(&StatusLine, aStatus, 12.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	if(g_Config.m_SndEnable == 0)
	{
		TextRender()->TextColor(MenuStyle::Warning);
		Ui()->DoLabel(&DetailLine, Localize("Voice playback needs game sound (snd_enable 1)."), 10.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	else if(Status == CSaguasVoice::EStatus::DISABLED || Status == CSaguasVoice::EStatus::NO_ROOM)
	{
		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&DetailLine, Localize("Enable voice chat and set a room."), 10.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	else
	{
		std::vector<CSaguasVoice::SPeerView> vPeers;
		Voice.GetPeers(vPeers);
		char aNames[384];
		aNames[0] = '\0';
		int Count = 0;
		const auto AppendName = [&](const char *pName, bool Speaking) {
			if(Count > 0)
				str_append(aNames, ", ", sizeof(aNames));
			str_append(aNames, pName, sizeof(aNames));
			if(Speaking)
			{
				str_append(aNames, " (", sizeof(aNames));
				str_append(aNames, Localize("talking"), sizeof(aNames));
				str_append(aNames, ")", sizeof(aNames));
			}
			Count++;
		};
		if(Status == CSaguasVoice::EStatus::CONNECTED || Status == CSaguasVoice::EStatus::CONNECTING)
		{
			AppendName(Localize("You"), Voice.IsTransmitting());
			for(const auto &Peer : vPeers)
				AppendName(Peer.m_aName, Peer.m_Speaking);
		}
		char aDetail[512];
		if(Count > 0)
			str_format(aDetail, sizeof(aDetail), "%s (%d): %s", Localize("In room"), Count, aNames);
		else
			str_format(aDetail, sizeof(aDetail), "%s: %s", Localize("In room"), Localize("nobody"));
		TextRender()->TextColor(MenuStyle::TextSecondary);
		Ui()->DoLabel(&DetailLine, aDetail, 10.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	CSaguasColumns Columns(&MainView);
	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), 2.0f * ROW_HEIGHT, Localize("Connection"));
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgVoiceEnable, SaguasRow(&Card), Localize("Enable voice chat"), &g_Config.m_SgVoiceEnable);
	static CLineInput s_VoiceRoomInput;
	s_VoiceRoomInput.SetBuffer(g_Config.m_SgVoiceRoom, sizeof(g_Config.m_SgVoiceRoom));
	s_VoiceRoomInput.SetEmptyText(Localize("room name"));
	const CUIRect RoomInput = SaguasFieldRow(Ui(), TextRender(), SaguasRow(&Card), Localize("Room"), 180.0f);
	Ui()->DoEditBox(&s_VoiceRoomInput, &RoomInput, 12.0f, IGraphics::CORNER_ALL);

	Card = SaguasCard(Ui(), TextRender(), Columns.Left(), SLIDER_HEIGHT + ROW_HEIGHT + NOTE_HEIGHT, Localize("Playback"));
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgVoiceVolume, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Voice volume"), &g_Config.m_SgVoiceVolume, 0, 100, "%");
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgVoiceOverlay, SaguasRow(&Card), Localize("Show in-game overlay"), &g_Config.m_SgVoiceOverlay);
	SaguasNote(Ui(), TextRender(), &Card, Localize("Voice chat uses the game sound output (snd_enable)."));

	Card = SaguasCard(Ui(), TextRender(), Columns.Right(), 3.0f * ROW_HEIGHT + 2.0f * SLIDER_HEIGHT + 30.0f, Localize("Microphone"));
	static CButtonContainer s_VoiceKeyButton;
	static CButtonContainer s_VoiceKeyClearButton;
	SaguasKeyRow(Ui(), TextRender(), GameClient()->m_KeyBinder, &s_VoiceKeyButton, &s_VoiceKeyClearButton, SaguasRow(&Card), Localize("Push-to-talk key"), &g_Config.m_SgVoiceKey, &g_Config.m_SgVoiceKeyModifier);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgVoiceMode, SaguasRow(&Card), Localize("Open microphone (voice activation)"), &g_Config.m_SgVoiceMode);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgVoiceMute, SaguasRow(&Card), Localize("Mute microphone"), &g_Config.m_SgVoiceMute);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgVoiceThreshold, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Voice threshold"), &g_Config.m_SgVoiceThreshold, 0, 100, "%", g_Config.m_SgVoiceMode != 0);
	SaguasSliderRow(Ui(), TextRender(), &g_Config.m_SgVoiceGain, SaguasRow(&Card, SLIDER_HEIGHT), Localize("Microphone gain"), &g_Config.m_SgVoiceGain, 25, 200, "%");

	// Level meter: shows whether you are loud enough to be heard.
	{
		const CUIRect Label = SaguasRow(&Card, 18.0f);
		CUIRect Bar = SaguasRow(&Card, 12.0f);
		Bar.HSplitTop(2.0f, nullptr, &Bar);
		const CSaguasVoice &Mic = GameClient()->m_SaguasVoice;
		const bool Live = Mic.Status() == CSaguasVoice::EStatus::CONNECTED;
		const bool PushToTalk = g_Config.m_SgVoiceMode == 0;
		const bool NoKey = PushToTalk && g_Config.m_SgVoiceKey == KEY_UNKNOWN;
		// The meter shows 0..30%: louder speech fills it, and most voices sit in the first third.
		constexpr float METER_MAX = 30.0f;
		const float Level = std::clamp(Mic.InputLevel() / METER_MAX, 0.0f, 1.0f);
		const float Threshold = std::clamp(g_Config.m_SgVoiceThreshold / METER_MAX, 0.0f, 1.0f);
		const bool Heard = Mic.IsTransmitting();

		const char *pText;
		ColorRGBA TextColor = MenuStyle::TextSecondary;
		if(g_Config.m_SgVoiceMute)
		{
			pText = Localize("Microphone muted");
			TextColor = MenuStyle::Warning;
		}
		else if(NoKey)
		{
			pText = Localize("No push-to-talk key: nobody hears you");
			TextColor = MenuStyle::Danger;
		}
		else if(!Live)
			pText = Localize("Join a room to test the microphone");
		else if(Heard)
		{
			pText = Localize("Others are hearing you");
			TextColor = MenuStyle::Success;
		}
		else if(!PushToTalk && g_Config.m_SgVoiceThreshold > 0 && Mic.InputLevel() > 0.5f && Mic.InputLevel() < g_Config.m_SgVoiceThreshold)
		{
			pText = Localize("Below the threshold: lower it until the bar turns green");
			TextColor = MenuStyle::Warning;
		}
		else
			pText = PushToTalk ? Localize("Hold the key and speak") : Localize("Speak to test");
		SaguasLabel(Ui(), TextRender(), Label, pText, 10.0f, TEXTALIGN_ML, TextColor);

		Bar.Draw(MenuStyle::SurfaceElevated, IGraphics::CORNER_ALL, Bar.h / 2.0f);
		if(Live && Level > 0.0f)
		{
			CUIRect Fill = Bar;
			Fill.w = std::max(Bar.h, Bar.w * Level);
			Fill.Draw(Heard ? MenuStyle::Success : MenuStyle::TextMuted, IGraphics::CORNER_ALL, Bar.h / 2.0f);
		}
		if(!PushToTalk)
		{
			CUIRect Mark = Bar;
			Mark.x += Bar.w * Threshold - 1.0f;
			Mark.w = 2.0f;
			Mark.HMargin(-3.0f, &Mark);
			Mark.Draw(MenuStyle::Warning, IGraphics::CORNER_NONE, 0.0f);
		}
	}

	Columns.End();
}

bool CMenus::ShowSaguasLogin()
{
	const CSaguasAccount &Account = GameClient()->m_SaguasAccount;
	// The setting is read once, so that the switch on the login screen does not close it.
	static const bool s_Enabled = g_Config.m_SgLoginScreen != 0;
	return s_Enabled && !m_SaguasLoginSkipped && Account.IsConfigured() && Account.Login() != CSaguasAccount::ELogin::LOGGED_IN;
}

void CMenus::RenderSaguasLogin(CUIRect Screen)
{
	CSaguasAccount &Account = GameClient()->m_SaguasAccount;
	const bool Waiting = Account.Login() == CSaguasAccount::ELogin::WAITING;
	const bool Starting = Account.Login() == CSaguasAccount::ELogin::STARTING;

	CUIRect Box, Row, Button;
	Box.w = std::min(380.0f, Screen.w - 20.0f);
	Box.h = 300.0f;
	Box.x = Screen.x + (Screen.w - Box.w) / 2.0f;
	Box.y = Screen.y + (Screen.h - Box.h) / 2.0f;
	MenuStyle::PanelBorder(Box, MenuStyle::Panel, 10.0f);
	Box.Margin(24.0f, &Box);

	Box.HSplitTop(44.0f, &Row, &Box);
	CUIRect Icon = Row;
	Icon.w = Icon.h;
	Icon.x = Row.x + (Row.w - Icon.w) / 2.0f;
	Icon.Draw(MenuStyle::Accent, IGraphics::CORNER_ALL, 8.0f);
	MenuStyle::Icon(Ui(), TextRender(), Icon, ICON_MEDAL, 20.0f, TextRender()->DefaultTextColor());
	Box.HSplitTop(10.0f, nullptr, &Box);
	Box.HSplitTop(28.0f, &Row, &Box);
	Ui()->DoLabel(&Row, "SAGUAS Client", 22.0f, TEXTALIGN_MC);
	Box.HSplitTop(20.0f, &Row, &Box);
	SaguasLabel(Ui(), TextRender(), Row, Waiting ? Localize("Continue in your browser and check this code:") : Localize("Complete goals on KoG and receive roles on Discord."), 11.5f, TEXTALIGN_MC, MenuStyle::TextSecondary);
	Box.HSplitTop(38.0f, &Row, &Box);
	if(Waiting)
		SaguasLabel(Ui(), TextRender(), Row, Account.LoginCode(), 26.0f, TEXTALIGN_MC, MenuStyle::Link);
	else if(Account.Error()[0] != '\0')
		SaguasLabel(Ui(), TextRender(), Row, Account.Error(), 11.0f, TEXTALIGN_MC, MenuStyle::Danger);

	Box.HSplitTop(8.0f, nullptr, &Box);
	Box.HSplitTop(36.0f, &Button, &Box);
	Box.HSplitTop(8.0f, nullptr, &Box);
	static CButtonContainer s_LoginButton, s_SkipButton;
	const char *pLoginText = Waiting ? Localize("Open the page again") : (Starting ? Localize("Connecting...") : Localize("Log in with Discord"));
	if(DoButton_Menu(&s_LoginButton, pLoginText, 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 6.0f, 0.3f, MenuStyle::Accent))
	{
		if(Waiting)
			Account.OpenLoginPage();
		else
			Account.StartLogin();
	}
	Box.HSplitTop(32.0f, &Button, &Box);
	Box.HSplitTop(8.0f, nullptr, &Box);
	const bool SkipClicked = DoButton_Menu(&s_SkipButton, Waiting ? Localize("Cancel") : Localize("Continue without logging in"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 6.0f, 0.3f, MenuStyle::SurfaceElevated);
	if(SkipClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
	{
		Account.CancelLogin();
		if(!Waiting)
			m_SaguasLoginSkipped = true;
	}
	Box.HSplitTop(ROW_HEIGHT, &Row, &Box);
	SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgLoginScreen, Row, Localize("Show this screen on startup"), &g_Config.m_SgLoginScreen);
}

void CMenus::RenderSettingsSaguasAchievements(CUIRect &MainView)
{
	CSaguasAccount &Account = GameClient()->m_SaguasAccount;
	// Logging in or out here must not bring up the login screen of the start menu.
	m_SaguasLoginSkipped = true;

	if(!Account.IsConfigured())
	{
		CUIRect InfoCard = SaguasCard(Ui(), TextRender(), &MainView, ROW_HEIGHT, "Discord");
		SaguasLabel(Ui(), TextRender(), SaguasRow(&InfoCard), Localize("Achievements are not available yet."), 11.5f, TEXTALIGN_ML, MenuStyle::TextMuted);
		return;
	}

	CUIRect Row;
	const auto DoAction = [&](CButtonContainer *pId, const char *pText, const ColorRGBA &Color) {
		CUIRect Action;
		Row.VSplitRight(130.0f, &Row, &Action);
		Row.VSplitRight(8.0f, &Row, nullptr);
		Action.HMargin(2.0f, &Action);
		return DoButton_Menu(pId, pText, 0, &Action, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.3f, Color) != 0;
	};

	const CSaguasAccount::ELogin Login = Account.Login();
	const bool LoggedIn = Login == CSaguasAccount::ELogin::LOGGED_IN;
	const bool ShowError = Account.Error()[0] != '\0';
	const bool ShowRoleHint = LoggedIn && (Account.NotMember() || Account.RoleError());
	const bool ShowKog = LoggedIn && Account.IsLoaded();
	const bool Linked = Account.KogName()[0] != '\0';
	constexpr float AccountRowHeight = 28.0f;
	const int NumRows = 1 + (ShowError ? 1 : 0) + (ShowRoleHint ? 1 : 0) + (ShowKog ? (Linked ? 1 : 2) : 0) + (LoggedIn ? 0 : 1);
	CUIRect Card = SaguasCard(Ui(), TextRender(), &MainView, (float)NumRows * AccountRowHeight, Localize("Account"));

	static CButtonContainer s_AccountButton, s_InviteButton, s_KogButton;
	char aText[256];
	Row = SaguasRow(&Card, AccountRowHeight);
	if(LoggedIn)
	{
		const bool LogoutClicked = DoAction(&s_AccountButton, Localize("Log out"), MenuStyle::SurfaceElevated);
		if(Account.IsLoaded())
			str_format(aText, sizeof(aText), "Discord: %s", Account.Name());
		else
			str_copy(aText, ShowError ? "Discord" : Localize("Loading..."));
		Ui()->DoLabel(&Row, aText, 12.0f, TEXTALIGN_ML);
		if(LogoutClicked)
		{
			Account.Logout();
			return;
		}
	}
	else if(Login == CSaguasAccount::ELogin::WAITING)
	{
		if(DoAction(&s_AccountButton, Localize("Cancel"), MenuStyle::SurfaceElevated))
			Account.CancelLogin();
		str_format(aText, sizeof(aText), "%s %s", Localize("Continue in your browser and check this code:"), Account.LoginCode());
		SaguasLabel(Ui(), TextRender(), Row, aText, 11.5f, TEXTALIGN_ML, MenuStyle::Link);
	}
	else
	{
		if(DoAction(&s_AccountButton, Login == CSaguasAccount::ELogin::STARTING ? Localize("Connecting...") : Localize("Log in with Discord"), MenuStyle::Accent))
			Account.StartLogin();
		SaguasLabel(Ui(), TextRender(), Row, Localize("Log in to receive your roles."), 11.5f, TEXTALIGN_ML, MenuStyle::TextSecondary);
	}

	if(ShowKog)
	{
		static char s_aKogName[64] = "";
		static CLineInput s_KogNameInput;
		if(!Linked)
			SaguasLabel(Ui(), TextRender(), SaguasRow(&Card, AccountRowHeight), Localize("Enter your KoG name to receive achievements and Discord roles."), 11.5f, TEXTALIGN_ML, MenuStyle::Link);
		Row = SaguasRow(&Card, AccountRowHeight);
		const char *pAction = Account.IsBusy() ? Localize("Loading...") : (Linked ? Localize("Refresh") : Localize("Link name"));
		const bool KogClicked = DoAction(&s_KogButton, pAction, Linked ? MenuStyle::SurfaceElevated : MenuStyle::Accent);
		if(Linked)
		{
			str_format(aText, sizeof(aText), "KoG: %s", Account.KogName());
			Ui()->DoLabel(&Row, aText, 12.0f, TEXTALIGN_ML);
		}
		else
		{
			s_KogNameInput.SetBuffer(s_aKogName, sizeof(s_aKogName));
			s_KogNameInput.SetEmptyText(Localize("Type your KoG name"));
			const CUIRect Field = SaguasFieldRow(Ui(), TextRender(), Row, Localize("Cannot be changed later"), Row.w * 0.55f);
			Ui()->DoEditBox(&s_KogNameInput, &Field, 12.0f, IGraphics::CORNER_ALL);
		}
		if(KogClicked)
		{
			// The name is permanent, so only link what the player typed.
			if(Linked || str_utf8_skip_whitespaces(s_aKogName)[0] != '\0')
				Account.Sync(Linked ? Account.KogName() : s_aKogName);
			else
				Ui()->SetActiveItem(&s_KogNameInput);
		}
	}
	if(ShowRoleHint)
	{
		Row = SaguasRow(&Card, AccountRowHeight);
		if(Account.NotMember() && Account.HasInvite() && DoAction(&s_InviteButton, Localize("Join the server"), MenuStyle::Accent))
			Account.OpenInvite();
		SaguasLabel(Ui(), TextRender(), Row, Account.NotMember() ? Localize("Join our Discord server to receive your roles.") : Localize("Discord did not accept a role. We will try again later."), 11.0f, TEXTALIGN_ML, MenuStyle::Warning);
	}
	if(ShowError)
		SaguasLabel(Ui(), TextRender(), SaguasRow(&Card, AccountRowHeight), Account.Error(), 11.0f, TEXTALIGN_ML, MenuStyle::Danger);
	if(!LoggedIn)
	{
		SaguasToggleRow(Ui(), TextRender(), &g_Config.m_SgLoginScreen, SaguasRow(&Card), Localize("Show the login screen on startup"), &g_Config.m_SgLoginScreen);
		return;
	}

	const std::vector<CSaguasAccount::SAchievement> &vAchievements = Account.Achievements();
	if(vAchievements.empty())
		return;
	const int NumUnlocked = (int)std::count_if(vAchievements.begin(), vAchievements.end(), [](const auto &Achievement) { return Achievement.m_Unlocked; });
	str_format(aText, sizeof(aText), "%d / %d", NumUnlocked, (int)vAchievements.size());
	constexpr float AchievementHeight = 42.0f;
	Card = SaguasCard(Ui(), TextRender(), &MainView, (float)vAchievements.size() * AchievementHeight, Localize("Achievements"));
	CUIRect Count = Card;
	Count.y -= CARD_TITLE_HEIGHT;
	Count.h = CARD_TITLE_HEIGHT - 6.0f;
	SaguasLabel(Ui(), TextRender(), Count, aText, 11.5f, TEXTALIGN_MR, MenuStyle::Link);
	for(const CSaguasAccount::SAchievement &Achievement : vAchievements)
	{
		CUIRect Icon, Info, State, Line;
		Row = SaguasRow(&Card, AchievementHeight);
		Row.HSplitBottom(8.0f, &Row, nullptr);
		Row.VSplitLeft(Row.h, &Icon, &Info);
		Info.VSplitLeft(10.0f, nullptr, &Info);
		Info.VSplitRight(110.0f, &Info, &State);
		Icon.Draw(Achievement.m_Unlocked ? MenuStyle::Accent : MenuStyle::SurfaceElevated, IGraphics::CORNER_ALL, 6.0f);
		MenuStyle::Icon(Ui(), TextRender(), Icon, Achievement.m_Unlocked ? ICON_MEDAL : FontIcon::LOCK, 14.0f, Achievement.m_Unlocked ? TextRender()->DefaultTextColor() : MenuStyle::TextMuted);

		Info.HSplitTop(15.0f, &Line, &Info);
		Ui()->DoLabel(&Line, Achievement.m_Name.c_str(), 12.0f, TEXTALIGN_ML);
		Info.HSplitTop(12.0f, &Line, &Info);
		SaguasLabel(Ui(), TextRender(), Line, Achievement.m_Description.c_str(), 9.5f, TEXTALIGN_ML, MenuStyle::TextSecondary);
		Info.HSplitBottom(3.0f, nullptr, &Line);
		Line.Draw(MenuStyle::TextMuted.WithMultipliedAlpha(0.35f), IGraphics::CORNER_ALL, 1.5f);
		Line.w *= std::clamp((float)Achievement.m_Progress / (float)Achievement.m_Target, 0.0f, 1.0f);
		if(Line.w > 0.0f)
			Line.Draw(MenuStyle::Success, IGraphics::CORNER_ALL, 1.5f);

		ColorRGBA StateColor = MenuStyle::Success;
		if(!Achievement.m_Unlocked)
		{
			str_format(aText, sizeof(aText), "%d / %d", Achievement.m_Progress, Achievement.m_Target);
			StateColor = MenuStyle::TextMuted;
		}
		else if(!Achievement.m_HasRole)
		{
			str_copy(aText, Localize("Unlocked"));
		}
		else if(Achievement.m_RoleGiven)
		{
			str_copy(aText, Localize("Role received"));
		}
		else
		{
			str_copy(aText, Localize("Role pending"));
			StateColor = MenuStyle::Warning;
		}
		SaguasLabel(Ui(), TextRender(), State, aText, 11.0f, TEXTALIGN_MR, StateColor);
	}
}
