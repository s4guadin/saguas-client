/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus_start.h"

#include "menus_style.h"

#include <algorithm>

#include <engine/client/updater.h>
#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/client_data.h>

#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/localization.h>
#include <game/version.h>

#if defined(CONF_PLATFORM_ANDROID)
#include <android/android_main.h>
#endif

void CMenusStart::EnsureButtonTextures()
{
	if(m_ButtonTexturesLoaded)
		return;
	m_aButtonTextures[0] = Graphics()->LoadTexture("saguas_menu_play.png", IStorage::TYPE_ALL);
	m_aButtonTextures[1] = Graphics()->LoadTexture("saguas_menu_demos.png", IStorage::TYPE_ALL);
	m_aButtonTextures[2] = Graphics()->LoadTexture("saguas_menu_editor.png", IStorage::TYPE_ALL);
	m_aButtonTextures[3] = Graphics()->LoadTexture("saguas_menu_settings.png", IStorage::TYPE_ALL);
	m_aButtonTextures[4] = Graphics()->LoadTexture("saguas_menu_server.png", IStorage::TYPE_ALL);
	m_BgTexture = Graphics()->LoadTexture("saguas_menu_bg.png", IStorage::TYPE_ALL);
	m_ButtonTexturesLoaded = true;
}

void CMenusStart::RenderStartMenu(CUIRect MainView)
{
	GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_START);
	EnsureButtonTextures();

	// Saguas start screen wallpaper
	if(!m_BgTexture.IsNullTexture())
	{
		const CUIRect *pScreen = Ui()->Screen();
		const float ImgAspect = 1920.0f / 1080.0f;
		float W = pScreen->w;
		float H = pScreen->h;
		if(W / H > ImgAspect)
			H = W / ImgAspect;
		else
			W = H * ImgAspect;
		Graphics()->TextureSet(m_BgTexture);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
		IGraphics::CQuadItem Quad(pScreen->x + (pScreen->w - W) * 0.5f, pScreen->y + (pScreen->h - H) * 0.5f, W, H);
		Graphics()->QuadsDrawTL(&Quad, 1);
		Graphics()->QuadsEnd();
	}

	// render logo
	const float LogoAspect = 840.0f / 334.0f;
	const float LogoHeight = 150.0f;
	const float LogoWidth = LogoHeight * LogoAspect;
	Graphics()->TextureSet(g_pData->m_aImages[IMAGE_BANNER].m_Id);
	Graphics()->QuadsBegin();
	Graphics()->SetColor(1, 1, 1, 1);
	IGraphics::CQuadItem QuadItem(MainView.w / 2 - LogoWidth / 2.0f, 18, LogoWidth, LogoHeight);
	Graphics()->QuadsDrawTL(&QuadItem, 1);
	Graphics()->QuadsEnd();

	auto DrawButtonArt = [this](const IGraphics::CTextureHandle &Texture, const CUIRect &Rect) {
		if(!Texture.IsValid())
			return;
		const bool Hovered = Ui()->MouseInside(&Rect);
		Graphics()->TextureSet(Texture);
		Graphics()->QuadsBegin();
		const float Brightness = Hovered ? 1.0f : 0.92f;
		Graphics()->SetColor(Brightness, Brightness, Brightness, 1.0f);
		IGraphics::CQuadItem Art(Rect.x, Rect.y, Rect.w, Rect.h);
		Graphics()->QuadsDrawTL(&Art, 1);
		Graphics()->QuadsEnd();
	};

	const float Rounding = 10.0f;
	const float VMargin = MainView.w / 2 - 150.0f;

	const float CardAspect = 1024.0f / 331.0f;
	const float FixedStack = 25.0f + 40.0f + 10.0f + 4.0f * 5.0f;
	const float CardHeight = std::clamp((MainView.h - 168.0f - 8.0f - FixedStack) / 5.0f, 48.0f, 97.0f);
	const float CardWidth = CardHeight * CardAspect;

	auto CardRect = [CardWidth](const CUIRect &Source) {
		CUIRect Card = Source;
		Card.x += (Card.w - CardWidth) * 0.5f;
		Card.w = CardWidth;
		return Card;
	};

	CUIRect Button;
	int NewPage = -1;

	CUIRect ExtMenu;
	MainView.VSplitLeft(30.0f, nullptr, &ExtMenu);
	ExtMenu.VSplitLeft(100.0f, &ExtMenu, nullptr);

	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_DiscordButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_DiscordButton, Localize("Discord"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Client()->ViewLink(Localize("https://ddnet.org/discord"));
	}

	ExtMenu.HSplitBottom(5.0f, &ExtMenu, nullptr); // little space
	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_LearnButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_LearnButton, Localize("Learn"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Client()->ViewLink(Localize("https://wiki.ddnet.org/"));
	}

	ExtMenu.HSplitBottom(5.0f, &ExtMenu, nullptr); // little space
	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_TutorialButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_TutorialButton, Localize("Tutorial"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		GameClient()->m_Menus.JoinTutorial();
	}

	ExtMenu.HSplitBottom(5.0f, &ExtMenu, nullptr); // little space
	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_WebsiteButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_WebsiteButton, Localize("Website"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
	{
		Client()->ViewLink("https://ddnet.org/");
	}

	ExtMenu.HSplitBottom(5.0f, &ExtMenu, nullptr); // little space
	ExtMenu.HSplitBottom(20.0f, &ExtMenu, &Button);
	static CButtonContainer s_NewsButton;
	if(GameClient()->m_Menus.DoButton_Menu(&s_NewsButton, Localize("News"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, g_Config.m_UiUnreadNews ? ColorRGBA(0.0f, 1.0f, 0.0f, 0.25f) : ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || CheckHotKey(KEY_N))
		NewPage = CMenus::PAGE_NEWS;

	CUIRect Menu;
	MainView.VMargin(VMargin, &Menu);
	Menu.HSplitBottom(25.0f, &Menu, nullptr);

	Menu.HSplitBottom(40.0f, &Menu, &Button);
	static CButtonContainer s_QuitButton;
	bool UsedEscape = false;
	if(GameClient()->m_Menus.DoButton_Menu(&s_QuitButton, Localize("Quit"), 0, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)) || (UsedEscape = Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE)) || CheckHotKey(KEY_Q))
	{
		if(UsedEscape || GameClient()->Editor()->HasUnsavedData() || (GameClient()->CurrentRaceTime() / 60 >= g_Config.m_ClConfirmQuitTime && g_Config.m_ClConfirmQuitTime >= 0))
		{
			GameClient()->m_Menus.ShowQuitPopup();
		}
		else
		{
			Client()->Quit();
		}
	}

	Menu.HSplitBottom(10.0f, &Menu, nullptr);
	Menu.HSplitBottom(CardHeight, &Menu, &Button);
	CUIRect SettingsCard = CardRect(Button);
	static CButtonContainer s_SettingsButton;
	const bool SettingsClicked = GameClient()->m_Menus.DoButton_Menu(&s_SettingsButton, "", 0, &SettingsCard, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));
	DrawButtonArt(m_aButtonTextures[3], SettingsCard);
	if(SettingsClicked || CheckHotKey(KEY_S))
		NewPage = CMenus::PAGE_SETTINGS;

	Menu.HSplitBottom(5.0f, &Menu, nullptr); // little space
	Menu.HSplitBottom(CardHeight, &Menu, &Button);
	CUIRect ServerCard = CardRect(Button);
	static CButtonContainer s_LocalServerButton;

	const bool LocalServerRunning = GameClient()->m_LocalServer.IsServerRunning();
	if(LocalServerRunning)
	{
		CUIRect JoinButton, StopButton;
		ServerCard.VSplitMid(&JoinButton, &StopButton, 5.0f);
		if(GameClient()->m_Menus.DoButton_Menu(&s_LocalServerButton, Localize("Join"), 0, &JoinButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L, Rounding, 0.5f, ColorRGBA(0.0f, 1.0f, 0.0f, 0.25f)) || CheckHotKey(KEY_J))
		{
			GameClient()->m_LocalServer.Connect();
		}
		static CButtonContainer s_StopServerButton;
		if(GameClient()->m_Menus.DoButton_Menu(&s_StopServerButton, Localize("Stop server"), 0, &StopButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R, Rounding, 0.5f, ColorRGBA(1.0f, 0.0f, 0.0f, 0.25f), &s_LocalServerButton) || CheckHotKey(KEY_R))
		{
			GameClient()->m_LocalServer.KillServer();
		}
	}
	else
	{
		const bool ServerClicked = GameClient()->m_Menus.DoButton_Menu(&s_LocalServerButton, "", 0, &ServerCard, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));
		DrawButtonArt(m_aButtonTextures[4], ServerCard);
		if(ServerClicked || CheckHotKey(KEY_R))
		{
			GameClient()->m_LocalServer.RunServer({});
		}
	}

	Menu.HSplitBottom(5.0f, &Menu, nullptr); // little space
	Menu.HSplitBottom(CardHeight, &Menu, &Button);
	CUIRect EditorCard = CardRect(Button);
	static CButtonContainer s_MapEditorButton;
	const bool EditorClicked = GameClient()->m_Menus.DoButton_Menu(&s_MapEditorButton, "", 0, &EditorCard, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));
	DrawButtonArt(m_aButtonTextures[2], EditorCard);
	if(EditorClicked || CheckHotKey(KEY_E))
	{
		g_Config.m_ClEditor = 1;
		Input()->MouseModeRelative();
	}

	Menu.HSplitBottom(5.0f, &Menu, nullptr); // little space
	Menu.HSplitBottom(CardHeight, &Menu, &Button);
	CUIRect DemosCard = CardRect(Button);
	static CButtonContainer s_DemoButton;
	const bool DemosClicked = GameClient()->m_Menus.DoButton_Menu(&s_DemoButton, "", 0, &DemosCard, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));
	DrawButtonArt(m_aButtonTextures[1], DemosCard);
	if(DemosClicked || CheckHotKey(KEY_D))
	{
		NewPage = CMenus::PAGE_DEMOS;
	}

	Menu.HSplitBottom(5.0f, &Menu, nullptr); // little space
	Menu.HSplitBottom(CardHeight, &Menu, &Button);
	CUIRect PlayCard = CardRect(Button);
	static CButtonContainer s_PlayButton;
	const bool PlayClicked = GameClient()->m_Menus.DoButton_Menu(&s_PlayButton, "", 0, &PlayCard, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, Rounding, 0.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.0f));
	DrawButtonArt(m_aButtonTextures[0], PlayCard);
	if(PlayClicked || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER) || CheckHotKey(KEY_P))
	{
		NewPage = g_Config.m_UiPage >= CMenus::PAGE_INTERNET && g_Config.m_UiPage <= CMenus::PAGE_FAVORITE_COMMUNITY_5 ? g_Config.m_UiPage : CMenus::PAGE_INTERNET;
	}

	// render version
	CUIRect CurVersion, ConsoleButton;
	MainView.HSplitBottom(45.0f, nullptr, &CurVersion);
	CurVersion.VSplitRight(40.0f, &CurVersion, nullptr);
	CurVersion.HSplitTop(20.0f, &ConsoleButton, &CurVersion);
	CurVersion.HSplitTop(5.0f, nullptr, &CurVersion);
	ConsoleButton.VSplitRight(40.0f, nullptr, &ConsoleButton);
	Ui()->DoLabel(&CurVersion, "SAGUAS " SAGUAS_VERSION "  |  DDNet " GAME_RELEASE_VERSION, 14.0f, TEXTALIGN_MR);

	static CButtonContainer s_ConsoleButton;
	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
	if(GameClient()->m_Menus.DoButton_Menu(&s_ConsoleButton, FontIcon::TERMINAL, 0, &ConsoleButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.1f)))
	{
		GameClient()->m_GameConsole.Toggle(CGameConsole::CONSOLETYPE_LOCAL);
	}
	TextRender()->SetRenderFlags(0);
	TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

	CUIRect VersionUpdate;
	MainView.HSplitBottom(20.0f, nullptr, &VersionUpdate);
	VersionUpdate.VMargin(VMargin, &VersionUpdate);

	// saguas: updates of this client
	const CSaguasUpdate::EState SaguasState = GameClient()->m_SaguasUpdate.State();
	const bool SaguasUpdateShown = SaguasState >= CSaguasUpdate::EState::DOWNLOADING;
	if(SaguasUpdateShown)
	{
		CUIRect Action;
		VersionUpdate.VSplitRight(100.0f, &VersionUpdate, &Action);
		VersionUpdate.VSplitRight(10.0f, &VersionUpdate, nullptr);
		char aText[128];
		static CButtonContainer s_SaguasUpdateButton;
		if(SaguasState == CSaguasUpdate::EState::DOWNLOADING)
		{
			str_format(aText, sizeof(aText), Localize("Downloading SAGUAS %s"), GameClient()->m_SaguasUpdate.NewVersion());
			Ui()->RenderProgressBar(Action, GameClient()->m_SaguasUpdate.Progress() / 100.0f);
		}
		else if(SaguasState == CSaguasUpdate::EState::READY)
		{
			str_format(aText, sizeof(aText), Localize("SAGUAS %s is ready"), GameClient()->m_SaguasUpdate.NewVersion());
			if(GameClient()->m_Menus.DoButton_Menu(&s_SaguasUpdateButton, Localize("Restart"), 0, &Action, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, MenuStyle::Accent))
			{
				if(GameClient()->Editor()->HasUnsavedData())
					GameClient()->m_Menus.ShowQuitPopup();
				else
					Client()->Restart();
			}
		}
		else
		{
			str_format(aText, sizeof(aText), Localize("Could not install SAGUAS %s"), GameClient()->m_SaguasUpdate.NewVersion());
			if(GameClient()->m_Menus.DoButton_Menu(&s_SaguasUpdateButton, Localize("Download"), 0, &Action, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, MenuStyle::Accent))
				GameClient()->m_SaguasUpdate.OpenDownloadPage();
		}
		Ui()->DoLabel(&VersionUpdate, aText, 14.0f, TEXTALIGN_ML);
	}
#if defined(CONF_AUTOUPDATE)
	CUIRect UpdateButton;
	VersionUpdate.VSplitRight(100.0f, &VersionUpdate, &UpdateButton);
	VersionUpdate.VSplitRight(10.0f, &VersionUpdate, nullptr);

	char aBuf[128];
	const IUpdater::EUpdaterState State = Updater()->GetCurrentState();
	const bool NeedUpdate = str_comp(Client()->LatestVersion(), "0");

	if(State == IUpdater::CLEAN && NeedUpdate)
	{
		static CButtonContainer s_VersionUpdate;
		if(GameClient()->m_Menus.DoButton_Menu(&s_VersionUpdate, Localize("Update now"), 0, &UpdateButton, BUTTONFLAG_LEFT, 0, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		{
			Updater()->InitiateUpdate();
		}
	}
	else if(State == IUpdater::NEED_RESTART)
	{
		static CButtonContainer s_VersionUpdate;
		if(GameClient()->m_Menus.DoButton_Menu(&s_VersionUpdate, Localize("Restart"), 0, &UpdateButton, BUTTONFLAG_LEFT, 0, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		{
			Client()->Restart();
		}
	}
	else if(State >= IUpdater::GETTING_MANIFEST && State < IUpdater::NEED_RESTART)
	{
		Ui()->RenderProgressBar(UpdateButton, Updater()->GetCurrentPercent() / 100.0f);
	}

	if(State == IUpdater::CLEAN && NeedUpdate)
	{
		str_format(aBuf, sizeof(aBuf), Localize("DDNet %s is out!"), Client()->LatestVersion());
		TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
	}
	else if(State == IUpdater::CLEAN)
	{
		aBuf[0] = '\0';
	}
	else if(State >= IUpdater::GETTING_MANIFEST && State < IUpdater::NEED_RESTART)
	{
		char aCurrentFile[64];
		Updater()->GetCurrentFile(aCurrentFile, sizeof(aCurrentFile));
		str_format(aBuf, sizeof(aBuf), Localize("Downloading %s:"), aCurrentFile);
	}
	else if(State == IUpdater::FAIL)
	{
		str_copy(aBuf, Localize("Update failed! Check log…"));
		TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
	}
	else if(State == IUpdater::NEED_RESTART)
	{
		str_copy(aBuf, Localize("DDNet Client updated!"));
		TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
	}
	Ui()->DoLabel(&VersionUpdate, aBuf, 14.0f, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
#elif defined(CONF_INFORM_UPDATE)
	if(!SaguasUpdateShown && str_comp(Client()->LatestVersion(), "0") != 0)
	{
		CUIRect DownloadButton;
		VersionUpdate.VSplitRight(100.0f, &VersionUpdate, &DownloadButton);
		VersionUpdate.VSplitRight(10.0f, &VersionUpdate, nullptr);

		static CButtonContainer s_DownloadButton;
		if(GameClient()->m_Menus.DoButton_Menu(&s_DownloadButton, Localize("Download"), 0, &DownloadButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		{
			Client()->ViewLink("https://ddnet.org/downloads/");
		}

		char aBuf[64];
		str_format(aBuf, sizeof(aBuf), Localize("DDNet %s is out!"), Client()->LatestVersion());
		SLabelProperties UpdateLabelProps;
		UpdateLabelProps.SetColor(ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
		Ui()->DoLabel(&VersionUpdate, aBuf, 14.0f, TEXTALIGN_ML, UpdateLabelProps);
	}
#endif

	if(NewPage != -1)
	{
		GameClient()->m_Menus.SetShowStart(false);
		GameClient()->m_Menus.SetMenuPage(NewPage);
	}
}

bool CMenusStart::CheckHotKey(int Key) const
{
	return !Input()->ShiftIsPressed() && !Input()->ModifierIsPressed() && !Input()->AltIsPressed() && // no modifier
	       Input()->KeyPress(Key) &&
	       !GameClient()->m_GameConsole.IsActive();
}
