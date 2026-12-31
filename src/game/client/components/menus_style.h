#ifndef GAME_CLIENT_COMPONENTS_MENUS_STYLE_H
#define GAME_CLIENT_COMPONENTS_MENUS_STYLE_H

#include <base/color.h>

#include <engine/graphics.h>
#include <engine/textrender.h>

#include <game/client/ui.h>

namespace MenuStyle
{
	// Dark petrol palette: petrol #0B4F4A for what is on, yellow #FFDF00 for marks, light text, on almost black.
	inline const ColorRGBA Panel(0.027f, 0.051f, 0.078f, 0.92f);
	inline const ColorRGBA Surface(0.039f, 0.078f, 0.106f, 0.95f);
	inline const ColorRGBA SurfaceElevated(0.078f, 0.165f, 0.188f, 0.96f);
	inline const ColorRGBA Border(0.137f, 0.267f, 0.290f, 0.60f);
	inline const ColorRGBA Accent(0.043f, 0.310f, 0.290f, 0.97f);
	// For switches, bars and thin borders, where the accent would be too dark to see.
	inline const ColorRGBA AccentBright(0.110f, 0.604f, 0.561f, 1.00f);
	inline const ColorRGBA TabInactive(0.090f, 0.176f, 0.200f, 0.95f);
	inline const ColorRGBA TabHover(0.067f, 0.220f, 0.227f, 0.95f);
	inline const ColorRGBA RowAlt(1.0f, 1.0f, 1.0f, 0.035f);
	inline const ColorRGBA TextSecondary(0.827f, 0.894f, 0.882f, 1.00f);
	inline const ColorRGBA TextMuted(0.660f, 0.780f, 0.768f, 1.00f);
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

	// Draws an icon of the icon font in the middle of the rect.
	inline void Icon(CUi *pUi, ITextRender *pTextRender, const CUIRect &Rect, const char *pIcon, float Size, const ColorRGBA &Color)
	{
		pTextRender->SetFontPreset(EFontPreset::ICON_FONT);
		pTextRender->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
		pTextRender->TextColor(Color);
		pUi->DoLabel(&Rect, pIcon, Size, TEXTALIGN_MC);
		pTextRender->TextColor(pTextRender->DefaultTextColor());
		pTextRender->SetRenderFlags(0);
		pTextRender->SetFontPreset(EFontPreset::DEFAULT_FONT);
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
