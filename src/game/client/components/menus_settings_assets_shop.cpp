#include "menus.h"
#include "menus_style.h"

#include <base/math.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/http.h>
#include <engine/image.h>
#include <engine/shared/json.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <game/client/animstate.h>
#include <game/client/gameclient.h>
#include <game/client/ui_listbox.h>
#include <game/localization.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

using namespace std::chrono_literals;

enum
{
	SHOP_CAT_SKINS = 0,
	SHOP_CAT_GAMESKINS,
	SHOP_CAT_EMOTICONS,
	SHOP_CAT_PARTICLES,
	SHOP_CAT_ENTITIES,
	SHOP_CAT_COUNT,
};

static const int SHOP_PAGE_SIZE = 20;

static const char *gs_apShopApiNames[SHOP_CAT_COUNT] = {
	"skin",
	"gameskin",
	"emoticon",
	"particle",
	"entity",
};

struct SShopItem
{
	int m_Id = 0;
	char m_aName[128] = "";
	char m_aLocalName[50] = "";
	char m_aAuthor[64] = "";
	char m_aFilePath[192] = "";
	char m_aThumbPath[192] = "";
	int m_ThumbWidth = 0;
	int m_ThumbHeight = 0;
	bool m_Downloaded = false;
	bool m_Downloading = false;
	bool m_TextureRequested = false;
	bool m_NeedsRefresh = false;
	IGraphics::CTextureHandle m_ThumbTexture;
	std::shared_ptr<IHttpRequest> m_pThumbRequest;
	std::shared_ptr<IHttpRequest> m_pDownloadRequest;
};

static int s_ShopCategory = SHOP_CAT_SKINS;
static std::vector<SShopItem> s_vShopItems;
static int s_ShopPage = 1;
static int s_ShopTotal = 0;
static int s_ShopSelected = -1;
static bool s_ShopListPending = false;
static bool s_ShopListLoaded = false;
static std::shared_ptr<IHttpRequest> s_pShopListRequest;
static char s_aShopQuery[64] = "";
static CLineInputBuffered<64> s_ShopQueryInput;
static bool s_ShopQueryDirty = false;
static std::chrono::nanoseconds s_ShopQueryTime = 0ns;
static char s_aShopStatus[192] = "";
static bool s_ShopStatusError = false;

static void ShopClearItems(IGraphics *pGraphics)
{
	if(s_pShopListRequest)
	{
		s_pShopListRequest->Abort();
		s_pShopListRequest = nullptr;
	}
	for(SShopItem &Item : s_vShopItems)
	{
		if(Item.m_pThumbRequest)
		{
			Item.m_pThumbRequest->Abort();
			Item.m_pThumbRequest = nullptr;
		}
		if(Item.m_pDownloadRequest)
		{
			Item.m_pDownloadRequest->Abort();
			Item.m_pDownloadRequest = nullptr;
		}
		pGraphics->UnloadTexture(&Item.m_ThumbTexture);
	}
	s_vShopItems.clear();
	s_ShopSelected = -1;
	s_ShopTotal = 0;
	s_ShopListPending = false;
}

static void ShopSanitizeName(char *pOut, size_t OutSize, const char *pName, size_t MaxLength)
{
	size_t Out = 0;
	for(size_t i = 0; pName[i] != '\0' && Out + 1 < OutSize && Out < MaxLength; i++)
	{
		const char c = pName[i];
		if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')
			pOut[Out++] = c;
		else
			pOut[Out++] = '_';
	}
	if(Out == 0)
	{
		str_copy(pOut, "teedata", OutSize);
		return;
	}
	pOut[Out] = '\0';
}

static void ShopDestination(char *pOut, size_t OutSize, int Category, const char *pLocalName)
{
	switch(Category)
	{
	case SHOP_CAT_SKINS:
		str_format(pOut, OutSize, "skins/%s.png", pLocalName);
		break;
	case SHOP_CAT_GAMESKINS:
		str_format(pOut, OutSize, "assets/game/%s.png", pLocalName);
		break;
	case SHOP_CAT_EMOTICONS:
		str_format(pOut, OutSize, "assets/emoticons/%s.png", pLocalName);
		break;
	case SHOP_CAT_PARTICLES:
		str_format(pOut, OutSize, "assets/particles/%s.png", pLocalName);
		break;
	case SHOP_CAT_ENTITIES:
	default:
		str_format(pOut, OutSize, "assets/entities/%s.png", pLocalName);
		break;
	}
}

static void ShopCreateDestinationFolder(IStorage *pStorage, int Category)
{
	switch(Category)
	{
	case SHOP_CAT_SKINS:
		pStorage->CreateFolder("skins", IStorage::TYPE_SAVE);
		break;
	case SHOP_CAT_GAMESKINS:
		pStorage->CreateFolder("assets", IStorage::TYPE_SAVE);
		pStorage->CreateFolder("assets/game", IStorage::TYPE_SAVE);
		break;
	case SHOP_CAT_EMOTICONS:
		pStorage->CreateFolder("assets", IStorage::TYPE_SAVE);
		pStorage->CreateFolder("assets/emoticons", IStorage::TYPE_SAVE);
		break;
	case SHOP_CAT_PARTICLES:
		pStorage->CreateFolder("assets", IStorage::TYPE_SAVE);
		pStorage->CreateFolder("assets/particles", IStorage::TYPE_SAVE);
		break;
	case SHOP_CAT_ENTITIES:
	default:
		pStorage->CreateFolder("assets", IStorage::TYPE_SAVE);
		pStorage->CreateFolder("assets/entities", IStorage::TYPE_SAVE);
		break;
	}
}

static int ShopAssetTab(int Category)
{
	switch(Category)
	{
	case SHOP_CAT_GAMESKINS: return ASSETS_TAB_GAME;
	case SHOP_CAT_EMOTICONS: return ASSETS_TAB_EMOTICONS;
	case SHOP_CAT_PARTICLES: return ASSETS_TAB_PARTICLES;
	case SHOP_CAT_ENTITIES: return ASSETS_TAB_ENTITIES;
	default: return -1;
	}
}

static const char *ShopCategoryLabel(int Category)
{
	switch(Category)
	{
	case SHOP_CAT_SKINS: return Localize("Skins");
	case SHOP_CAT_GAMESKINS: return Localize("Gameskins");
	case SHOP_CAT_EMOTICONS: return Localize("Emoticons");
	case SHOP_CAT_PARTICLES: return Localize("Particles");
	case SHOP_CAT_ENTITIES: return Localize("Entities");
	default: return "";
	}
}

static const char *ShopCreditPrefix(int Category)
{
	switch(Category)
	{
	case SHOP_CAT_SKINS: return Localize("Skins provided by");
	case SHOP_CAT_GAMESKINS: return Localize("Gameskins provided by");
	case SHOP_CAT_EMOTICONS: return Localize("Emoticons provided by");
	case SHOP_CAT_PARTICLES: return Localize("Particles provided by");
	case SHOP_CAT_ENTITIES: return Localize("Entities provided by");
	default: return "";
	}
}

static void ShopSetStatus(const char *pStatus, bool Error = false)
{
	str_copy(s_aShopStatus, pStatus);
	s_ShopStatusError = Error;
}

static void ShopRequestThumbnail(IHttp *pHttp, SShopItem &Item)
{
	if(Item.m_TextureRequested || Item.m_aThumbPath[0] == '\0')
		return;
	Item.m_TextureRequested = true;

	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "https://teedata.net/databasev2%s", Item.m_aThumbPath);

	std::unique_ptr<IHttpRequest> pRequest = HttpGet(aUrl);
	pRequest->Timeout(CTimeout{5000, 15000, 1000, 10});
	pRequest->MaxResponseSize(8 * 1024 * 1024);
	pRequest->FailOnErrorStatus(false);
	pRequest->LogProgress(HTTPLOG::NONE);
	Item.m_pThumbRequest = std::shared_ptr<IHttpRequest>(std::move(pRequest));
	pHttp->Run(Item.m_pThumbRequest);
}

static void ShopStartList(IHttp *pHttp, IGraphics *pGraphics)
{
	ShopClearItems(pGraphics);
	s_aShopStatus[0] = '\0';
	s_ShopStatusError = false;
	s_ShopListLoaded = false;
	s_ShopListPending = true;

	char aEscapedQuery[256];
	EscapeUrl(aEscapedQuery, sizeof(aEscapedQuery), s_aShopQuery);

	char aUrl[1024];
	if(s_aShopQuery[0] != '\0')
	{
		str_format(aUrl, sizeof(aUrl), "https://teedata.net/api/%s/read?page=%d&limit=%d&status=accepted&name=%s",
			gs_apShopApiNames[s_ShopCategory], s_ShopPage, SHOP_PAGE_SIZE, aEscapedQuery);
	}
	else
	{
		str_format(aUrl, sizeof(aUrl), "https://teedata.net/api/%s/read?page=%d&limit=%d&status=accepted",
			gs_apShopApiNames[s_ShopCategory], s_ShopPage, SHOP_PAGE_SIZE);
	}

	std::unique_ptr<IHttpRequest> pRequest = HttpGet(aUrl);
	pRequest->Timeout(CTimeout{5000, 15000, 1000, 10});
	pRequest->FailOnErrorStatus(false);
	pRequest->LogProgress(HTTPLOG::FAILURE);
	s_pShopListRequest = std::shared_ptr<IHttpRequest>(std::move(pRequest));
	pHttp->Run(s_pShopListRequest);
}

static void ShopPollList(IHttp *pHttp, IGraphics *pGraphics, IStorage *pStorage)
{
	if(!s_ShopListPending || !s_pShopListRequest || !s_pShopListRequest->Done())
		return;

	s_ShopListPending = false;
	s_ShopListLoaded = true;

	const int Status = s_pShopListRequest->StatusCode();
	json_value *pRoot = s_pShopListRequest->ResultJson();
	s_pShopListRequest = nullptr;

	if(Status != 200 || pRoot == nullptr)
	{
		char aStatus[192];
		str_format(aStatus, sizeof(aStatus), Localize("Could not load the shop (HTTP %d)"), Status);
		ShopSetStatus(aStatus, true);
		if(pRoot != nullptr)
			json_value_free(pRoot);
		return;
	}

	const json_value *pResult = json_object_get(pRoot, "result");
	if(pResult->type != json_object)
	{
		ShopSetStatus(Localize("Could not load the shop"), true);
		json_value_free(pRoot);
		return;
	}

	const json_value *pTotalCount = json_object_get(pResult, "totalCount");
	if(pTotalCount->type == json_integer)
		s_ShopTotal = json_int_get(pTotalCount);

	const json_value *pItems = json_object_get(pResult, "items");
	if(pItems->type == json_array)
	{
		const int NumItems = json_array_length(pItems);
		for(int i = 0; i < NumItems; i++)
		{
			const json_value *pObject = json_array_get(pItems, i);
			if(pObject->type != json_object)
				continue;

			SShopItem Item;
			const json_value *pId = json_object_get(pObject, "id");
			if(pId->type == json_integer)
				Item.m_Id = json_int_get(pId);

			const json_value *pName = json_object_get(pObject, "name");
			if(pName->type == json_string)
				str_copy(Item.m_aName, json_string_get(pName));

			const json_value *pFilePath = json_object_get(pObject, "file_path");
			if(pFilePath->type == json_string)
				str_copy(Item.m_aFilePath, json_string_get(pFilePath));

			const json_value *pThumbPath = json_object_get(pObject, "thumbnail_path");
			if(pThumbPath->type == json_string)
				str_copy(Item.m_aThumbPath, json_string_get(pThumbPath));
			if(Item.m_aThumbPath[0] == '\0')
				str_copy(Item.m_aThumbPath, Item.m_aFilePath);

			const json_value *pAuthor = json_object_get(pObject, "author");
			if(pAuthor->type == json_object)
			{
				const json_value *pAuthorName = json_object_get(pAuthor, "name");
				if(pAuthorName->type == json_string)
					str_copy(Item.m_aAuthor, json_string_get(pAuthorName));
			}

			const size_t MaxNameLength = s_ShopCategory == SHOP_CAT_SKINS ? 23 : 48;
			ShopSanitizeName(Item.m_aLocalName, sizeof(Item.m_aLocalName), Item.m_aName, MaxNameLength);

			char aDestination[IO_MAX_PATH_LENGTH];
			ShopDestination(aDestination, sizeof(aDestination), s_ShopCategory, Item.m_aLocalName);
			Item.m_Downloaded = pStorage->FileExists(aDestination, IStorage::TYPE_SAVE);

			s_vShopItems.push_back(std::move(Item));
		}
	}
	json_value_free(pRoot);

	if(s_ShopSelected < 0 && !s_vShopItems.empty())
		s_ShopSelected = 0;

	for(SShopItem &Item : s_vShopItems)
		ShopRequestThumbnail(pHttp, Item);
}

static void ShopPollThumbnails(IGraphics *pGraphics)
{
	for(SShopItem &Item : s_vShopItems)
	{
		if(!Item.m_pThumbRequest || !Item.m_pThumbRequest->Done())
			continue;

		std::shared_ptr<IHttpRequest> pRequest = std::move(Item.m_pThumbRequest);
		Item.m_pThumbRequest = nullptr;

		if(pRequest->State() != EHttpState::DONE || pRequest->StatusCode() != 200)
			continue;

		unsigned char *pData = nullptr;
		size_t DataSize = 0;
		pRequest->Result(&pData, &DataSize);
		if(pData == nullptr || DataSize == 0)
			continue;

		CImageInfo Image;
		if(pGraphics->LoadPng(Image, pData, DataSize, "teedata thumbnail"))
		{
			Item.m_ThumbWidth = (int)Image.m_Width;
			Item.m_ThumbHeight = (int)Image.m_Height;
			Item.m_ThumbTexture = pGraphics->LoadTextureRawMove(Image, 0, "teedata thumbnail");
		}
		Image.Free();
	}
}

static void ShopStartDownload(IHttp *pHttp, IStorage *pStorage, SShopItem &Item)
{
	if(Item.m_Downloading)
		return;

	char aDestination[IO_MAX_PATH_LENGTH];
	ShopDestination(aDestination, sizeof(aDestination), s_ShopCategory, Item.m_aLocalName);
	ShopCreateDestinationFolder(pStorage, s_ShopCategory);

	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "https://teedata.net/databasev2%s", Item.m_aFilePath);

	std::unique_ptr<IHttpRequest> pRequest = HttpGetBoth(aUrl, pStorage, aDestination, IStorage::TYPE_SAVE);
	pRequest->Timeout(CTimeout{5000, 30000, 1000, 30});
	pRequest->MaxResponseSize(20 * 1024 * 1024);
	pRequest->SkipByFileTime(false);
	pRequest->FailOnErrorStatus(false);
	pRequest->LogProgress(HTTPLOG::FAILURE);
	Item.m_pDownloadRequest = std::shared_ptr<IHttpRequest>(std::move(pRequest));
	Item.m_Downloading = true;
	pHttp->Run(Item.m_pDownloadRequest);
}

static void ShopPollDownloads(IStorage *pStorage)
{
	for(SShopItem &Item : s_vShopItems)
	{
		if(!Item.m_pDownloadRequest || !Item.m_pDownloadRequest->Done())
			continue;

		std::shared_ptr<IHttpRequest> pRequest = std::move(Item.m_pDownloadRequest);
		Item.m_pDownloadRequest = nullptr;
		Item.m_Downloading = false;

		char aDestination[IO_MAX_PATH_LENGTH];
		ShopDestination(aDestination, sizeof(aDestination), s_ShopCategory, Item.m_aLocalName);
		const bool Success = (pRequest->State() == EHttpState::DONE && pRequest->StatusCode() == 200) ||
				     pStorage->FileExists(aDestination, IStorage::TYPE_SAVE);
		if(Success)
		{
			Item.m_Downloaded = true;
			Item.m_NeedsRefresh = true;
		}
		else
		{
			char aStatus[192];
			str_format(aStatus, sizeof(aStatus), Localize("Download failed (HTTP %d)"), pRequest->StatusCode());
			ShopSetStatus(aStatus, true);
		}
	}
}

static void ShopDrawTextureFit(IGraphics *pGraphics, IGraphics::CTextureHandle Texture, int TextureWidth, int TextureHeight, const CUIRect &Rect)
{
	if(!Texture.IsValid() || TextureWidth <= 0 || TextureHeight <= 0)
		return;

	const float Scale = std::min(Rect.w / (float)TextureWidth, Rect.h / (float)TextureHeight);
	const float Width = TextureWidth * Scale;
	const float Height = TextureHeight * Scale;

	pGraphics->WrapClamp();
	pGraphics->TextureSet(Texture);
	pGraphics->QuadsBegin();
	pGraphics->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
	IGraphics::CQuadItem QuadItem(Rect.x + (Rect.w - Width) / 2.0f, Rect.y + (Rect.h - Height) / 2.0f, Width, Height);
	pGraphics->QuadsDrawTL(&QuadItem, 1);
	pGraphics->QuadsEnd();
	pGraphics->WrapNormal();
}

void CMenus::RenderAssetsShop(CUIRect MainView)
{
	// Poll network requests.
	ShopPollList(Http(), Graphics(), Storage());
	ShopPollThumbnails(Graphics());
	ShopPollDownloads(Storage());

	// Deferred query to avoid one request per keystroke.
	if(s_ShopQueryDirty && time_get_nanoseconds() - s_ShopQueryTime > 500ms)
	{
		s_ShopQueryDirty = false;
		str_copy(s_aShopQuery, s_ShopQueryInput.GetString());
		s_ShopPage = 1;
		ShopStartList(Http(), Graphics());
	}

	if(!s_ShopListLoaded && !s_ShopListPending)
		ShopStartList(Http(), Graphics());

	for(SShopItem &Item : s_vShopItems)
	{
		if(!Item.m_NeedsRefresh)
			continue;
		Item.m_NeedsRefresh = false;
		if(s_ShopCategory == SHOP_CAT_SKINS)
		{
			// Not m_Skins.Refresh: the tees in the game must also get their new textures.
			GameClient()->RefreshSkins(CSkinDescriptor::FLAG_SIX);
		}
		else
		{
			const int Tab = ShopAssetTab(s_ShopCategory);
			if(Tab >= 0)
				ClearCustomItems(Tab);
		}
	}

	const auto ApplyItem = [&](const SShopItem &Item) {
		switch(s_ShopCategory)
		{
		case SHOP_CAT_SKINS:
			str_copy(g_Config.m_ClPlayerSkin, Item.m_aLocalName);
			GameClient()->m_Skins.Find(Item.m_aLocalName);
			GameClient()->m_Skins.SkinList().ForceRefresh();
			break;		case SHOP_CAT_GAMESKINS:
			str_copy(g_Config.m_ClAssetGame, Item.m_aLocalName);
			ClearCustomItems(ASSETS_TAB_GAME);
			break;
		case SHOP_CAT_EMOTICONS:
			str_copy(g_Config.m_ClAssetEmoticons, Item.m_aLocalName);
			ClearCustomItems(ASSETS_TAB_EMOTICONS);
			break;
		case SHOP_CAT_PARTICLES:
			str_copy(g_Config.m_ClAssetParticles, Item.m_aLocalName);
			ClearCustomItems(ASSETS_TAB_PARTICLES);
			break;
		case SHOP_CAT_ENTITIES:
			str_copy(g_Config.m_ClAssetsEntities, Item.m_aLocalName);
			ClearCustomItems(ASSETS_TAB_ENTITIES);
			break;
		}
		char aApplied[192];
		str_format(aApplied, sizeof(aApplied), Localize("Applied: %s"), Item.m_aName);
		ShopSetStatus(aApplied);
	};

	CUIRect ToolBar, BottomBar;
	MainView.HSplitTop(26.0f, &ToolBar, &MainView);
	MainView.HSplitTop(8.0f, nullptr, &MainView);
	MainView.HSplitBottom(22.0f, &MainView, &BottomBar);
	MainView.HSplitBottom(8.0f, &MainView, nullptr);

	// Category tabs, search field and refresh.
	CUIRect RefreshButton, SearchRect;
	ToolBar.VSplitRight(26.0f, &ToolBar, &RefreshButton);
	ToolBar.VSplitRight(8.0f, &ToolBar, nullptr);
	ToolBar.VSplitRight(210.0f, &ToolBar, &SearchRect);
	ToolBar.VSplitRight(10.0f, &ToolBar, nullptr);

	static CButtonContainer s_aShopCategoryButtons[SHOP_CAT_COUNT] = {};
	const float CategoryWidth = ToolBar.w / (float)SHOP_CAT_COUNT;
	for(int Category = 0; Category < SHOP_CAT_COUNT; Category++)
	{
		CUIRect Button;
		ToolBar.VSplitLeft(CategoryWidth, &Button, &ToolBar);
		Button.Margin(1.0f, &Button);
		const int Corners = Category == 0 ? IGraphics::CORNER_L : (Category == SHOP_CAT_COUNT - 1 ? IGraphics::CORNER_R : IGraphics::CORNER_NONE);
		if(DoButton_TabAccent(&s_aShopCategoryButtons[Category], ShopCategoryLabel(Category), s_ShopCategory == Category, &Button, Corners))
		{
			if(s_ShopCategory != Category)
			{
				s_ShopCategory = Category;
				s_ShopPage = 1;
				s_ShopSelected = -1;
				ShopStartList(Http(), Graphics());
			}
		}
	}

	SearchRect.HMargin(1.0f, &SearchRect);
	if(Ui()->DoEditBox_Search(&s_ShopQueryInput, &SearchRect, 14.0f, !Ui()->IsPopupOpen() && !GameClient()->m_GameConsole.IsActive()))
	{
		s_ShopQueryDirty = true;
		s_ShopQueryTime = time_get_nanoseconds();
	}

	TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
	static CButtonContainer s_ShopRefreshId;
	RefreshButton.Margin(1.0f, &RefreshButton);
	if(DoButton_Menu(&s_ShopRefreshId, FontIcon::ARROW_ROTATE_RIGHT, 0, &RefreshButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, MenuStyle::SurfaceElevated))
	{
		s_ShopPage = 1;
		ShopStartList(Http(), Graphics());
	}
	TextRender()->SetRenderFlags(0);
	TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);

	// Preview panel and item grid.
	CUIRect PreviewPanel, Grid;
	MainView.VSplitLeft(210.0f, &PreviewPanel, &Grid);
	Grid.VSplitLeft(10.0f, nullptr, &Grid);

	SShopItem *pSelected = (s_ShopSelected >= 0 && s_ShopSelected < (int)s_vShopItems.size()) ? &s_vShopItems[s_ShopSelected] : nullptr;

	MenuStyle::PanelBorder(PreviewPanel, MenuStyle::Surface, 6.0f);
	{
		CUIRect Panel = PreviewPanel;
		Panel.Margin(12.0f, &Panel);

		CUIRect TitleRect, DividerRect, ImageRect, InfoRect, ActionsRect, DownloadAction, UseAction;
		Panel.HSplitTop(18.0f, &TitleRect, &Panel);
		Panel.HSplitTop(8.0f, nullptr, &Panel);
		Panel.HSplitTop(1.0f, &DividerRect, &Panel);
		Panel.HSplitTop(10.0f, nullptr, &Panel);
		Panel.HSplitTop(170.0f, &ImageRect, &Panel);
		Panel.HSplitTop(10.0f, nullptr, &Panel);
		Panel.HSplitBottom(26.0f, &Panel, &ActionsRect);
		InfoRect = Panel;

		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&TitleRect, Localize("Preview"), 11.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		DividerRect.Draw(MenuStyle::Border, IGraphics::CORNER_NONE, 0.0f);

		ImageRect.Draw(MenuStyle::Panel, IGraphics::CORNER_ALL, 5.0f);
		ImageRect.Margin(6.0f, &ImageRect);

		bool ShowTee = false;
		CTeeRenderInfo TeeInfo;
		if(pSelected != nullptr && s_ShopCategory == SHOP_CAT_SKINS && pSelected->m_Downloaded)
		{
			const CSkin *pSkin = GameClient()->m_Skins.Find(pSelected->m_aLocalName);
			if(pSkin != nullptr)
			{
				TeeInfo.Apply(pSkin);
				TeeInfo.ApplyColors(g_Config.m_ClPlayerUseCustomColor, g_Config.m_ClPlayerColorBody, g_Config.m_ClPlayerColorFeet);
				TeeInfo.m_Size = 80.0f;
				ShowTee = true;
			}
		}

		if(ShowTee)
		{
			const float Time = (float)(time_get_nanoseconds().count() % 10000000000LL) / 1000000000.0f;
			vec2 OffsetToMid;
			CRenderTools::GetRenderTeeOffsetToRenderedTee(CAnimState::GetIdle(), &TeeInfo, OffsetToMid);
			vec2 Center = vec2(ImageRect.x + ImageRect.w / 2.0f, ImageRect.y + ImageRect.h / 2.0f + OffsetToMid.y);
			Center.y += std::sin(Time * 2.0f) * 1.5f;

			vec2 Direction = normalize(vec2(std::sin(Time * 0.9f), 0.15f));
			int Emote = EMOTE_NORMAL;
			const vec2 MouseDelta = Ui()->MousePos() - Center;
			if(length(MouseDelta) < 100.0f)
			{
				Direction = normalize(vec2(MouseDelta.x, std::max(MouseDelta.y, 0.5f)));
				Emote = EMOTE_HAPPY;
			}
			RenderTools()->RenderTee(CAnimState::GetIdle(), &TeeInfo, Emote, Direction, Center);
		}
		else if(pSelected != nullptr && pSelected->m_ThumbTexture.IsValid())
		{
			ShopDrawTextureFit(Graphics(), pSelected->m_ThumbTexture, pSelected->m_ThumbWidth, pSelected->m_ThumbHeight, ImageRect);
		}
		else
		{
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&ImageRect, Localize("No preview"), 12.0f, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		if(pSelected != nullptr)
		{
			CUIRect NameRect, AuthorRect, StateRect;
			InfoRect.HSplitTop(16.0f, &NameRect, &InfoRect);
			InfoRect.HSplitTop(13.0f, &AuthorRect, &InfoRect);
			InfoRect.HSplitTop(8.0f, nullptr, &InfoRect);
			InfoRect.HSplitTop(16.0f, &StateRect, &InfoRect);

			char aBuf[256];
			str_utf8_truncate(aBuf, sizeof(aBuf), pSelected->m_aName, 22);
			Ui()->DoLabel(&NameRect, aBuf, 13.0f, TEXTALIGN_ML);

			char aAuthor[64];
			str_utf8_truncate(aAuthor, sizeof(aAuthor), pSelected->m_aAuthor, 20);
			str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Author"), aAuthor);
			TextRender()->TextColor(MenuStyle::TextSecondary);
			Ui()->DoLabel(&AuthorRect, aBuf, 11.0f, TEXTALIGN_ML);

			if(pSelected->m_Downloading)
			{
				TextRender()->TextColor(MenuStyle::Warning);
				Ui()->DoLabel(&StateRect, Localize("Downloading..."), 11.0f, TEXTALIGN_ML);
			}
			else if(pSelected->m_Downloaded)
			{
				TextRender()->TextColor(MenuStyle::Success);
				Ui()->DoLabel(&StateRect, Localize("Downloaded"), 11.0f, TEXTALIGN_ML);
			}
			else
			{
				TextRender()->TextColor(MenuStyle::TextMuted);
				Ui()->DoLabel(&StateRect, Localize("Not downloaded"), 11.0f, TEXTALIGN_ML);
			}
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			ActionsRect.VSplitMid(&DownloadAction, &UseAction, 6.0f);
			if(pSelected->m_Downloading)
			{
				DownloadAction.Draw(MenuStyle::SurfaceElevated, IGraphics::CORNER_ALL, 5.0f);
				TextRender()->TextColor(MenuStyle::Warning);
				Ui()->DoLabel(&DownloadAction, Localize("Downloading..."), 11.0f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
			else
			{
				static CButtonContainer s_PreviewDownloadButton;
				if(DoButton_Menu(&s_PreviewDownloadButton, Localize("Download asset"), 0, &DownloadAction, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, MenuStyle::SurfaceElevated))
					ShopStartDownload(Http(), Storage(), *pSelected);
			}

			if(pSelected->m_Downloaded)
			{
				static CButtonContainer s_PreviewUseButton;
				if(DoButton_Menu(&s_PreviewUseButton, Localize("Use"), 0, &UseAction, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, MenuStyle::Accent))
					ApplyItem(*pSelected);
			}
			else
			{
				UseAction.Draw(MenuStyle::Panel, IGraphics::CORNER_ALL, 5.0f);
				TextRender()->TextColor(MenuStyle::TextMuted);
				Ui()->DoLabel(&UseAction, Localize("Use"), 11.0f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}
		else
		{
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&InfoRect, Localize("Select an item"), 11.0f, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}

	// Item grid.
	if(s_ShopListPending)
	{
		Ui()->DoLabel(&Grid, Localize("Loading..."), 14.0f, TEXTALIGN_MC);
	}
	else if(s_vShopItems.empty())
	{
		Ui()->DoLabel(&Grid, s_aShopStatus[0] != '\0' ? s_aShopStatus : Localize("No results"), 14.0f, TEXTALIGN_MC);
	}
	else
	{
		static CListBox s_ShopListBox;
		const int ItemsPerRow = std::max(1, (int)(Grid.w / 190.0f));
		const float CardHeight = 214.0f;
		s_ShopListBox.DoStart(CardHeight, (int)s_vShopItems.size(), ItemsPerRow, 2, s_ShopSelected, &Grid, false);

		static CButtonContainer s_aDownloadButtons[SHOP_PAGE_SIZE];
		static CButtonContainer s_aUseButtons[SHOP_PAGE_SIZE];

		for(int i = 0; i < (int)s_vShopItems.size(); i++)
		{
			SShopItem &Item = s_vShopItems[i];
			const CListboxItem ListItem = s_ShopListBox.DoNextItem(&Item, s_ShopSelected == i, 6.0f);
			if(!ListItem.m_Visible)
				continue;
			if(ListItem.m_Selected)
				s_ShopSelected = i;

			const bool CardHot = Ui()->HotItem() == &Item;
			const bool CardActive = s_ShopSelected == i;

			CUIRect Card = ListItem.m_Rect;
			Card.Margin(5.0f, &Card);
			Card.Draw(CardActive ? MenuStyle::AccentBright : (CardHot ? MenuStyle::TabHover : MenuStyle::Border), IGraphics::CORNER_ALL, 6.0f);
			Card.Margin(1.0f, &Card);
			Card.Draw(MenuStyle::Surface, IGraphics::CORNER_ALL, 5.0f);
			Card.Margin(6.0f, &Card);

			CUIRect ThumbRect, NameRect, AuthorRect, ButtonsRect, DownloadRect, UseRect;
			Card.HSplitTop(132.0f, &ThumbRect, &Card);
			Card.HSplitTop(8.0f, nullptr, &Card);
			Card.HSplitTop(16.0f, &NameRect, &Card);
			Card.HSplitTop(12.0f, &AuthorRect, &Card);
			Card.HSplitBottom(22.0f, &Card, &ButtonsRect);
			ButtonsRect.VSplitMid(&DownloadRect, &UseRect, 4.0f);

			ThumbRect.Draw(MenuStyle::Panel, IGraphics::CORNER_ALL, 4.0f);
			CUIRect ThumbInner = ThumbRect;
			ThumbInner.Margin(4.0f, &ThumbInner);
			ShopDrawTextureFit(Graphics(), Item.m_ThumbTexture, Item.m_ThumbWidth, Item.m_ThumbHeight, ThumbInner);

			char aBuf[192];
			str_utf8_truncate(aBuf, sizeof(aBuf), Item.m_aName, 26);
			Ui()->DoLabel(&NameRect, aBuf, 12.0f, TEXTALIGN_MC);
			str_utf8_truncate(aBuf, sizeof(aBuf), Item.m_aAuthor, 28);
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&AuthorRect, aBuf, 10.0f, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			if(Item.m_Downloading)
			{
				DownloadRect.Draw(MenuStyle::SurfaceElevated, IGraphics::CORNER_ALL, 4.0f);
				TextRender()->TextColor(MenuStyle::Warning);
				Ui()->DoLabel(&DownloadRect, Localize("Downloading..."), 10.0f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
			else if(DoButton_Menu(&s_aDownloadButtons[i % SHOP_PAGE_SIZE], Localize("Download asset"), 0, &DownloadRect, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, MenuStyle::SurfaceElevated))
			{
				ShopStartDownload(Http(), Storage(), Item);
			}

			if(Item.m_Downloaded)
			{
				if(DoButton_Menu(&s_aUseButtons[i % SHOP_PAGE_SIZE], Localize("Use"), 0, &UseRect, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, MenuStyle::Accent))
				{
					ApplyItem(Item);
				}
			}
			else
			{
				UseRect.Draw(MenuStyle::Panel, IGraphics::CORNER_ALL, 4.0f);
				TextRender()->TextColor(MenuStyle::TextMuted);
				Ui()->DoLabel(&UseRect, Localize("Use"), 10.0f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
		}

		const int NewSelected = s_ShopListBox.DoEnd();
		if(NewSelected >= 0 && NewSelected != s_ShopSelected)
			s_ShopSelected = NewSelected;
	}

	// Credits and page controls.
	CUIRect CreditsRect, PageRect;
	BottomBar.VSplitRight(220.0f, &CreditsRect, &PageRect);

	const char *pPrefix = ShopCreditPrefix(s_ShopCategory);
	const float FontSize = 13.0f;
	const float PrefixWidth = TextRender()->TextWidth(FontSize, pPrefix);
	CUIRect PrefixRect, LinkRect, RestRect;
	CreditsRect.VSplitLeft(PrefixWidth + 5.0f, &PrefixRect, &RestRect);
	Ui()->DoLabel(&PrefixRect, pPrefix, FontSize, TEXTALIGN_ML);

	const float LinkWidth = TextRender()->TextWidth(FontSize, "Teedata") + 2.0f;
	RestRect.VSplitLeft(LinkWidth, &LinkRect, &RestRect);

	static char s_ShopTeedataLinkId;
	const ColorRGBA LinkColor = Ui()->HotItem() == &s_ShopTeedataLinkId ? ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f) : MenuStyle::Link;
	TextRender()->TextColor(LinkColor);
	Ui()->DoLabel(&LinkRect, "Teedata", FontSize, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	CUIRect Underline;
	LinkRect.HSplitBottom(1.0f, nullptr, &Underline);
	Underline.Draw(LinkColor, IGraphics::CORNER_NONE, 0.0f);
	if(Ui()->DoButtonLogic(&s_ShopTeedataLinkId, 0, &LinkRect, BUTTONFLAG_LEFT))
		Client()->ViewLink("https://teedata.net/");

	Ui()->DoLabel(&RestRect, ".", FontSize, TEXTALIGN_ML);

	if(s_aShopStatus[0] != '\0' && !s_vShopItems.empty())
	{
		if(s_ShopStatusError)
			TextRender()->TextColor(MenuStyle::Danger);
		Ui()->DoLabel(&CreditsRect, s_aShopStatus, 10.0f, TEXTALIGN_MR);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	const int TotalPages = std::max(1, (s_ShopTotal + SHOP_PAGE_SIZE - 1) / SHOP_PAGE_SIZE);
	static CButtonContainer s_ShopPrevPageId;
	static CButtonContainer s_ShopNextPageId;
	CUIRect PrevRect, NextRect, PageLabelRect;
	PageRect.VSplitRight(24.0f, &PageRect, &NextRect);
	PageRect.VSplitRight(70.0f, &PageRect, &PageLabelRect);
	PageRect.VSplitRight(24.0f, &PageRect, &PrevRect);
	PrevRect.Margin(1.0f, &PrevRect);
	NextRect.Margin(1.0f, &NextRect);

	if(DoButton_Menu(&s_ShopPrevPageId, "<", 0, &PrevRect, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, s_ShopPage > 1 ? MenuStyle::SurfaceElevated : MenuStyle::Panel) && s_ShopPage > 1)
	{
		s_ShopPage--;
		ShopStartList(Http(), Graphics());
	}
	if(DoButton_Menu(&s_ShopNextPageId, ">", 0, &NextRect, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, s_ShopPage < TotalPages ? MenuStyle::SurfaceElevated : MenuStyle::Panel) && s_ShopPage < TotalPages)
	{
		s_ShopPage++;
		ShopStartList(Http(), Graphics());
	}

	char aPage[32];
	str_format(aPage, sizeof(aPage), "%d / %d", s_ShopPage, TotalPages);
	TextRender()->TextColor(MenuStyle::TextSecondary);
	Ui()->DoLabel(&PageLabelRect, aPage, 12.0f, TEXTALIGN_MC);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
}
