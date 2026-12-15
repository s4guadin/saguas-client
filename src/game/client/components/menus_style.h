#ifndef GAME_CLIENT_COMPONENTS_MENUS_STYLE_H
#define GAME_CLIENT_COMPONENTS_MENUS_STYLE_H

#include <base/color.h>

#include <engine/graphics.h>
#include <engine/textrender.h>

#include <game/client/ui.h>

namespace MenuStyle
{
	inline const ColorRGBA Panel(0.035f, 0.047f, 0.078f, 0.88f);
	inline const ColorRGBA Surface(0.055f, 0.073f, 0.115f, 0.94f);
	inline const ColorRGBA SurfaceElevated(0.075f, 0.10f, 0.16f, 0.96f);
	inline const ColorRGBA Border(0.12f, 0.17f, 0.27f, 0.9f);
	inline const ColorRGBA Accent(0.19f, 0.36f, 1.0f, 0.95f);
	inline const ColorRGBA TabInactive(0.065f, 0.09f, 0.15f, 0.9f);
	inline const ColorRGBA TabHover(0.10f, 0.14f, 0.23f, 0.95f);
	inline const ColorRGBA RowAlt(1.0f, 1.0f, 1.0f, 0.035f);
	inline const ColorRGBA TextSecondary(0.61f, 0.66f, 0.75f, 1.0f);
	inline const ColorRGBA TextMuted(0.42f, 0.47f, 0.56f, 1.0f);
	inline const ColorRGBA Success(0.26f, 0.79f, 0.54f, 1.0f);
	inline const ColorRGBA Warning(0.90f, 0.72f, 0.36f, 1.0f);
	inline const ColorRGBA Danger(0.90f, 0.42f, 0.47f, 1.0f);
	inline const ColorRGBA Link(0.45f, 0.68f, 1.0f, 1.0f);

	inline void SectionHeader(CUi *pUi, ITextRender *pTextRender, CUIRect *pRect, const char *pTitle, const char *pDescription = nullptr)
	{
		CUIRect Title, Description;
		pRect->HSplitTop(22.0f, &Title, pRect);
		pUi->DoLabel(&Title, pTitle, 16.0f, TEXTALIGN_ML);

		if(pDescription != nullptr && pDescription[0] != '\0')
		{
			pRect->HSplitTop(15.0f, &Description, pRect);
			pTextRender->TextColor(TextSecondary);
			pUi->DoLabel(&Description, pDescription, 11.0f, TEXTALIGN_ML);
			pTextRender->TextColor(pTextRender->DefaultTextColor());
		}

		pRect->HSplitTop(8.0f, nullptr, pRect);
	}

	inline void SectionLabel(CUi *pUi, ITextRender *pTextRender, CUIRect *pRect, const char *pText)
	{
		CUIRect Label;
		pRect->HSplitTop(16.0f, &Label, pRect);
		pTextRender->TextColor(TextMuted);
		pUi->DoLabel(&Label, pText, 10.0f, TEXTALIGN_ML);
		pTextRender->TextColor(pTextRender->DefaultTextColor());
	}

	inline void PanelBorder(const CUIRect &Rect, ColorRGBA Fill, float Rounding = 6.0f)
	{
		CUIRect BorderRect = Rect;
		BorderRect.Draw(Border, IGraphics::CORNER_ALL, Rounding);
		BorderRect.Margin(1.0f, &BorderRect);
		BorderRect.Draw(Fill, IGraphics::CORNER_ALL, Rounding - 1.0f);
	}
}

#endif // GAME_CLIENT_COMPONENTS_MENUS_STYLE_H
