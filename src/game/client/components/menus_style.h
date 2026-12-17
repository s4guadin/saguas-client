#ifndef GAME_CLIENT_COMPONENTS_MENUS_STYLE_H
#define GAME_CLIENT_COMPONENTS_MENUS_STYLE_H

#include <base/color.h>

#include <engine/graphics.h>
#include <engine/textrender.h>

#include <game/client/ui.h>

namespace MenuStyle
{
	// Brazil palette: blue #002776, green #009C3B, yellow #FFDF00, white #FFFFFF.
	inline const ColorRGBA Panel(0.0f, 0.035f, 0.145f, 0.92f);
	inline const ColorRGBA Surface(0.0f, 0.055f, 0.21f, 0.95f);
	inline const ColorRGBA SurfaceElevated(0.0f, 0.09f, 0.30f, 0.96f);
	inline const ColorRGBA Border(0.0f, 0.36f, 0.15f, 0.85f);
	inline const ColorRGBA Accent(0.0f, 0.612f, 0.231f, 0.95f);
	inline const ColorRGBA TabInactive(0.0f, 0.045f, 0.18f, 0.90f);
	inline const ColorRGBA TabHover(0.0f, 0.11f, 0.36f, 0.95f);
	inline const ColorRGBA RowAlt(1.0f, 1.0f, 1.0f, 0.035f);
	inline const ColorRGBA TextSecondary(0.82f, 0.89f, 0.98f, 1.0f);
	inline const ColorRGBA TextMuted(0.55f, 0.66f, 0.84f, 1.0f);
	inline const ColorRGBA Success(0.20f, 0.80f, 0.38f, 1.0f);
	inline const ColorRGBA Warning(1.0f, 0.875f, 0.0f, 1.0f);
	inline const ColorRGBA Danger(0.95f, 0.30f, 0.30f, 1.0f);
	inline const ColorRGBA Link(1.0f, 0.875f, 0.0f, 1.0f);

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
