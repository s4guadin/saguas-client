/* Saguas MAP STATS interface: map list, search, details and history.
 * Rendered inside the existing Saguas settings tab, never as a new tab. */

#include "menus.h"
#include "menus_style.h"

#include <base/str.h>
#include <base/time.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <game/client/components/saguas_mapstats.h>
#include <game/client/gameclient.h>
#include <game/client/lineinput.h>
#include <game/client/ui.h>
#include <game/localization.h>

#include <algorithm>
#include <vector>

using namespace SaguasMapStats;

namespace
{
	void SplitColumns(const CUIRect &Row, const float *pFractions, int Count, CUIRect *pOut)
	{
		CUIRect Rest = Row;
		for(int i = 0; i < Count; i++)
		{
			if(i == Count - 1)
			{
				pOut[i] = Rest;
			}
			else
			{
				Rest.VSplitLeft(Row.w * pFractions[i], &pOut[i], &Rest);
			}
		}
	}

	ColorRGBA DiffColor(int Result)
	{
		if(Result == RESULT_FIRST || Result == RESULT_RECORD)
			return MenuStyle::Success;
		if(Result == RESULT_EQUAL)
			return MenuStyle::Link;
		return MenuStyle::Warning;
	}
} // namespace

void CMenus::RenderSettingsMapStats(CUIRect MainView)
{
	CSaguasMapStats &Stats = GameClient()->m_SaguasMapStats;
	// The database is closed while recording is disabled. Reopen it on demand
	// so existing history stays browsable with the toggle off.
	if(!Stats.IsDbReady())
		Stats.RefreshSummaries();
	const bool Detail = m_MapStatsSelectedMapId >= 0;

	CUIRect Header, BackButton, TitleArea, PlayerArea;
	MainView.HSplitTop(26.0f, &Header, &MainView);
	const float BackWidth = Detail ? 132.0f : 86.0f;
	Header.VSplitLeft(BackWidth, &BackButton, &Header);
	Header.VSplitLeft(8.0f, nullptr, &Header);
	Header.VSplitLeft(Header.w - 250.0f, &TitleArea, &PlayerArea);
	static CButtonContainer s_BackButton;
	if(DoButton_Menu(&s_BackButton, Detail ? Localize("Back to maps") : Localize("Back"), 0, &BackButton, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.5f, MenuStyle::SurfaceElevated))
	{
		if(Detail)
		{
			m_MapStatsSelectedMapId = -1;
			m_MapStatsHistoryPage = 0;
			m_MapStatsListPage = 0;
		}
		else
		{
			m_MapStatsOpen = false;
		}
		return;
	}

	const char *pTitle = "MAP STATS";
	const SMapStatsSummary *pSelected = nullptr;
	if(Detail)
	{
		for(const SMapStatsSummary &Summary : Stats.Summaries())
		{
			if(Summary.m_MapId == m_MapStatsSelectedMapId)
			{
				pSelected = &Summary;
				break;
			}
		}
		if(pSelected == nullptr)
			m_MapStatsSelectedMapId = -1;
		else
		{
			pTitle = pSelected->m_aMap;
		}
	}
	Ui()->DoLabel(&TitleArea, pTitle, 18.0f, TEXTALIGN_ML);

	{
		char aPlayer[96];
		str_utf8_truncate(aPlayer, sizeof(aPlayer), Stats.PlayerNameForUi(), 28);
		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&PlayerArea, aPlayer, 10.0f, TEXTALIGN_MR);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	MainView.HSplitTop(6.0f, nullptr, &MainView);

	if(!Stats.IsDbReady())
	{
		CUIRect Msg;
		MainView.HSplitTop(24.0f, &Msg, &MainView);
		TextRender()->TextColor(MenuStyle::Danger);
		Ui()->DoLabel(&Msg, Localize("Map statistics database is unavailable."), 12.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		if(Stats.DbError()[0] != '\0')
		{
			MainView.HSplitTop(16.0f, &Msg, &MainView);
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&Msg, Stats.DbError(), 10.0f, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		return;
	}

	if(!Stats.IsEnabled())
	{
		CUIRect DisabledLabel;
		MainView.HSplitTop(14.0f, &DisabledLabel, &MainView);
		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&DisabledLabel, Localize("Recording is disabled in the Saguas tab. Existing data is preserved."), 10.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	if(!Detail)
	{
		// Search box.
		{
			CUIRect SearchRow, SearchBox, CountArea;
			MainView.HSplitTop(24.0f, &SearchRow, &MainView);
			SearchRow.VSplitLeft(SearchRow.w - 190.0f, &SearchBox, &CountArea);
			SearchRow.VSplitLeft(8.0f, nullptr, &SearchRow);
			m_MapStatsSearchInput.SetEmptyText(Localize("Search maps"));
			Ui()->DoEditBox(&m_MapStatsSearchInput, &SearchBox, 12.0f, IGraphics::CORNER_ALL);

			char aCount[64];
			str_format(aCount, sizeof(aCount), "%d %s", (int)Stats.Summaries().size(), Localize("maps"));
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&CountArea, aCount, 10.0f, TEXTALIGN_MR);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		MainView.HSplitTop(6.0f, nullptr, &MainView);

		// Header row.
		static const float s_aListFractions[7] = {0.30f, 0.16f, 0.09f, 0.08f, 0.08f, 0.08f, 0.21f};
		{
			CUIRect HeaderRow;
			MainView.HSplitTop(16.0f, &HeaderRow, &MainView);
			CUIRect Cols[7];
			SplitColumns(HeaderRow, s_aListFractions, 7, Cols);
			static const char *s_apListNames[7] = {"Map", "Best time", "Finishes", "Freezes", "Deaths", "Saves", "Last finish"};
			TextRender()->TextColor(MenuStyle::TextMuted);
			for(int i = 0; i < 7; i++)
			{
				const int Align = i == 0 ? TEXTALIGN_ML : (i == 6 ? TEXTALIGN_MR : TEXTALIGN_MC);
				Ui()->DoLabel(&Cols[i], Localize(s_apListNames[i]), 9.5f, Align);
			}
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		MainView.HSplitTop(2.0f, nullptr, &MainView);

		// Filter maps by the search text.
		const char *pSearch = m_MapStatsSearchInput.GetString();
		std::vector<const SMapStatsSummary *> vFiltered;
		vFiltered.reserve(Stats.Summaries().size());
		for(const SMapStatsSummary &Summary : Stats.Summaries())
		{
			if(pSearch == nullptr || pSearch[0] == '\0' || str_find_nocase(Summary.m_aMap, pSearch) != nullptr)
				vFiltered.push_back(&Summary);
		}

		CUIRect Footer, ListArea;
		MainView.HSplitBottom(26.0f, &ListArea, &Footer);
		MainView = ListArea;

		const float RowHeight = 26.0f;
		const int PageSize = std::max(1, (int)(ListArea.h / RowHeight));
		const int NumPages = std::max(1, ((int)vFiltered.size() + PageSize - 1) / PageSize);
		m_MapStatsListPage = std::clamp(m_MapStatsListPage, 0, NumPages - 1);
		const int Start = m_MapStatsListPage * PageSize;
		const int End = std::min((int)vFiltered.size(), Start + PageSize);

		if(vFiltered.empty())
		{
			CUIRect Empty;
			MainView.HSplitTop(40.0f, &Empty, &MainView);
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&Empty, Stats.Summaries().empty() ? Localize("No maps recorded yet.") : Localize("No maps match your search."), 12.0f, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		else
		{
			CUIRect ListCursor = ListArea;
			for(int i = Start; i < End; i++)
			{
				const SMapStatsSummary &Summary = *vFiltered[i];
				CUIRect Row;
				ListCursor.HSplitTop(RowHeight, &Row, &ListCursor);
				const void *pId = (const void *)(intptr_t)(Summary.m_MapId + 1);
				const int Click = Ui()->DoButtonLogic(pId, 0, &Row, BUTTONFLAG_LEFT);
				const bool Hovered = Ui()->HotItem() == pId;
				if(Hovered)
					Row.Draw(MenuStyle::SurfaceElevated, IGraphics::CORNER_ALL, 3.0f);
				else if((i - Start) % 2 == 1)
					Row.Draw(MenuStyle::RowAlt, IGraphics::CORNER_ALL, 3.0f);

				CUIRect Cols[7];
				SplitColumns(Row, s_aListFractions, 7, Cols);

				char aMap[96];
				str_utf8_truncate(aMap, sizeof(aMap), Summary.m_aMap, 34);
				Ui()->DoLabel(&Cols[0], aMap, 12.0f, TEXTALIGN_ML);

				char aBuf[64];
				if(Summary.m_HasBest)
				{
					FormatTimeMs(Summary.m_BestTimeMs, aBuf, sizeof(aBuf));
					TextRender()->TextColor(MenuStyle::Success);
					Ui()->DoLabel(&Cols[1], aBuf, 11.5f, TEXTALIGN_MC);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
				else
				{
					TextRender()->TextColor(MenuStyle::TextMuted);
					Ui()->DoLabel(&Cols[1], "-", 11.5f, TEXTALIGN_MC);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}

				str_format(aBuf, sizeof(aBuf), "%d", Summary.m_Finishes);
				Ui()->DoLabel(&Cols[2], aBuf, 11.5f, TEXTALIGN_MC);
				str_format(aBuf, sizeof(aBuf), "%d", Summary.m_Freezes);
				Ui()->DoLabel(&Cols[3], aBuf, 11.5f, TEXTALIGN_MC);
				str_format(aBuf, sizeof(aBuf), "%d", Summary.m_Deaths);
				Ui()->DoLabel(&Cols[4], aBuf, 11.5f, TEXTALIGN_MC);
				TextRender()->TextColor(MenuStyle::TextMuted);
				Ui()->DoLabel(&Cols[5], "n/a", 10.0f, TEXTALIGN_MC);
				TextRender()->TextColor(TextRender()->DefaultTextColor());

				if(Summary.m_HasLast)
				{
					char aDate[64];
					FormatDateTime(Summary.m_LastFinishedAt, aDate, sizeof(aDate));
					TextRender()->TextColor(MenuStyle::TextSecondary);
					Ui()->DoLabel(&Cols[6], aDate, 9.5f, TEXTALIGN_MR);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}
				else
				{
					TextRender()->TextColor(MenuStyle::TextMuted);
					Ui()->DoLabel(&Cols[6], "-", 10.0f, TEXTALIGN_MR);
					TextRender()->TextColor(TextRender()->DefaultTextColor());
				}

				if(Click)
				{
					m_MapStatsSelectedMapId = Summary.m_MapId;
					m_MapStatsHistoryPage = 0;
					Stats.LoadRuns(Summary.m_MapId);
					return;
				}
			}
		}

		// Footer with page controls.
		{
			CUIRect PageControls, Prev, Next;
			Footer.VSplitRight(170.0f, nullptr, &PageControls);
			static CButtonContainer s_PrevButton;
			static CButtonContainer s_NextButton;
			PageControls.VSplitLeft(58.0f, &Prev, &PageControls);
			PageControls.VSplitRight(58.0f, &PageControls, &Next);
			Prev.Margin(1.0f, &Prev);
			Next.Margin(1.0f, &Next);
			if(DoButton_Menu(&s_PrevButton, Localize("Prev"), 0, &Prev, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.4f, MenuStyle::SurfaceElevated))
				m_MapStatsListPage = std::max(0, m_MapStatsListPage - 1);
			if(DoButton_Menu(&s_NextButton, Localize("Next"), 0, &Next, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.4f, MenuStyle::SurfaceElevated))
				m_MapStatsListPage = std::min(NumPages - 1, m_MapStatsListPage + 1);
			char aPage[48];
			str_format(aPage, sizeof(aPage), "%d / %d", m_MapStatsListPage + 1, NumPages);
			Ui()->DoLabel(&PageControls, aPage, 10.0f, TEXTALIGN_MC);
		}
		return;
	}

	if(pSelected == nullptr)
	{
		m_MapStatsSelectedMapId = -1;
		CUIRect Msg;
		MainView.HSplitTop(24.0f, &Msg, &MainView);
		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&Msg, Localize("Map not found. Go back and refresh the list."), 11.0f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		return;
	}

	const SMapStatsSummary &Summary = *pSelected;

	// Overview cards: best time, aggregates and best-run skin.
	{
		CUIRect OverviewRow, Overview, SkinCard;
		MainView.HSplitTop(92.0f, &OverviewRow, &MainView);
		OverviewRow.VSplitRight(116.0f, &Overview, &SkinCard);
		Overview.VSplitRight(8.0f, &Overview, nullptr);
		MenuStyle::PanelBorder(Overview, MenuStyle::Surface);

		CUIRect Inner = Overview;
		Inner.Margin(11.0f, &Inner);
		CUIRect BestCol, StatsCols;
		Inner.VSplitLeft(190.0f, &BestCol, &StatsCols);
		StatsCols.VSplitLeft(6.0f, nullptr, &StatsCols);

		CUIRect BestLabel, BestValue, LastLabel;
		BestCol.HSplitTop(14.0f, &BestLabel, &BestCol);
		BestCol.HSplitTop(2.0f, nullptr, &BestCol);
		BestCol.HSplitTop(28.0f, &BestValue, &BestCol);
		BestCol.HSplitTop(2.0f, nullptr, &BestCol);
		BestCol.HSplitTop(14.0f, &LastLabel, &BestCol);
		Ui()->DoLabel(&BestLabel, Localize("BEST TIME"), 8.5f, TEXTALIGN_ML);
		if(Summary.m_HasBest)
		{
			char aBest[64];
			FormatTimeMs(Summary.m_BestTimeMs, aBest, sizeof(aBest));
			TextRender()->TextColor(MenuStyle::Success);
			Ui()->DoLabel(&BestValue, aBest, 22.0f, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		else
		{
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&BestValue, Localize("No finish yet"), 13.0f, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		if(Summary.m_HasLast)
		{
			char aLast[96];
			char aTime[64];
			char aDiff[64];
			FormatTimeMs(Summary.m_LastTimeMs, aTime, sizeof(aTime));
			if(Summary.m_LastDiffMs == 0)
				str_format(aLast, sizeof(aLast), "Last: %s (best)", aTime);
			else
			{
				FormatDiffMs(Summary.m_LastDiffMs, aDiff, sizeof(aDiff));
				str_format(aLast, sizeof(aLast), "Last: %s (%s)", aTime, aDiff);
			}
			TextRender()->TextColor(MenuStyle::TextSecondary);
			Ui()->DoLabel(&LastLabel, aLast, 9.5f, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		CUIRect Columns[3];
		StatsCols.VSplitLeft(StatsCols.w / 3.0f, &Columns[0], &StatsCols);
		StatsCols.VSplitLeft(StatsCols.w / 2.0f, &Columns[1], &StatsCols);
		Columns[2] = StatsCols;

		auto StatBlock = [&](CUIRect *pCol, const char *pLabel, const char *pValue, ColorRGBA ValueColor) {
			CUIRect LabelRect, ValueRect;
			pCol->HSplitTop(14.0f, &LabelRect, pCol);
			pCol->HSplitTop(22.0f, &ValueRect, pCol);
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&LabelRect, pLabel, 8.5f, TEXTALIGN_ML);
			TextRender()->TextColor(ValueColor);
			Ui()->DoLabel(&ValueRect, pValue, 13.0f, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
			pCol->HSplitTop(2.0f, nullptr, pCol);
		};

		char aValue[64];
		str_format(aValue, sizeof(aValue), "%d", Summary.m_Finishes);
		StatBlock(&Columns[0], Localize("FINISHES"), aValue, TextRender()->DefaultTextColor());
		str_format(aValue, sizeof(aValue), "%d", Summary.m_Attempts);
		StatBlock(&Columns[0], Localize("ATTEMPTS"), aValue, TextRender()->DefaultTextColor());

		str_format(aValue, sizeof(aValue), "%d", Summary.m_Freezes);
		StatBlock(&Columns[1], Localize("FREEZES"), aValue, TextRender()->DefaultTextColor());
		str_format(aValue, sizeof(aValue), "%d", Summary.m_Deaths);
		StatBlock(&Columns[1], Localize("DEATHS"), aValue, TextRender()->DefaultTextColor());

		StatBlock(&Columns[2], Localize("SAVES"), "n/a", MenuStyle::TextMuted);
		if(Summary.m_HasLast)
		{
			char aDate[64];
			FormatDateTime(Summary.m_LastFinishedAt, aDate, sizeof(aDate));
			Ui()->DoLabel(&Columns[2], aDate, 9.5f, TEXTALIGN_ML);
		}
		else
		{
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&Columns[2], "-", 11.0f, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}

		MenuStyle::PanelBorder(SkinCard, MenuStyle::Surface);
		if(Summary.m_aBestSkin[0] != '\0')
		{
			const CTeeRenderInfo TeeInfo = GetTeeRenderInfo(vec2(54.0f, 54.0f), Summary.m_aBestSkin, Summary.m_BestSkinUseCustomColor, Summary.m_BestSkinColorBody, Summary.m_BestSkinColorFeet);
			RenderTools()->RenderIdleTeeAtCenter(&TeeInfo, vec2(SkinCard.x + SkinCard.w * 0.5f, SkinCard.y + 42.0f), EMOTE_NORMAL);
			char aSkin[40];
			str_utf8_truncate(aSkin, sizeof(aSkin), Summary.m_aBestSkin, 14);
			CUIRect SkinLabel;
			SkinCard.HSplitBottom(18.0f, nullptr, &SkinLabel);
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&SkinLabel, aSkin, 8.5f, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
		else
		{
			TextRender()->TextColor(MenuStyle::TextMuted);
			Ui()->DoLabel(&SkinCard, Localize("No skin"), 9.5f, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}

	// Small transparency note about unavailable protocol events.
	{
		CUIRect Note;
		MainView.HSplitTop(4.0f, nullptr, &MainView);
		MainView.HSplitTop(12.0f, &Note, &MainView);
		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&Note, Localize("Local record only. Saves and times saved are not exposed by the DDNet protocol and are not counted."), 8.5f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	// Official DDNet online card (separate from local statistics).
	CUIRect OnlineCard;
	MainView.HSplitBottom(58.0f, &MainView, &OnlineCard);
	{
		MenuStyle::PanelBorder(OnlineCard, MenuStyle::Surface);
		CUIRect Inner = OnlineCard;
		Inner.Margin(8.0f, &Inner);
		CUIRect Action, ActionButton;
		Inner.VSplitRight(126.0f, &Inner, &Action);
		Inner.VSplitRight(8.0f, &Inner, nullptr);
		Action.VMargin(9.0f, &ActionButton);
		ActionButton.Margin(1.0f, &ActionButton);
		Action = ActionButton;

		TextRender()->TextColor(MenuStyle::TextMuted);
		CUIRect Line1, Line2;
		Inner.HSplitTop(12.0f, &Line1, &Inner);
		Ui()->DoLabel(&Line1, Localize("OFFICIAL DDNET (ONLINE) - SEPARATE FROM LOCAL RECORDS"), 8.0f, TEXTALIGN_ML);
		Inner.HSplitTop(15.0f, &Line2, &Inner);

		CSaguasMapStatsOnline &Online = Stats.Online();
		char aStatus[200];
		if(Online.Status() == CSaguasMapStatsOnline::EStatus::DONE)
		{
			const SMapStatsOnlineCache &Profile = Online.Profile();
			str_format(aStatus, sizeof(aStatus), "%s: #%d  |  %s: %d  |  %s: %d",
				Localize("Rank"), Profile.m_Rank, Localize("Points"), Profile.m_Points,
				Localize("Recent finishes"), Profile.m_LastFinishes);
			if(str_find(Online.StatusText(), "cache") != nullptr)
				str_append(aStatus, Localize("  |  cached (15 min)"), sizeof(aStatus));
		}
		else if(Online.Status() == CSaguasMapStatsOnline::EStatus::IDLE)
		{
			str_copy(aStatus, Localize("Local records are offline. Official DDNet profile is queried only on demand."), sizeof(aStatus));
		}
		else
		{
			str_copy(aStatus, Online.StatusText(), sizeof(aStatus));
		}
		TextRender()->TextColor(Online.Status() == CSaguasMapStatsOnline::EStatus::ERROR ? MenuStyle::Warning : MenuStyle::TextSecondary);
		Ui()->DoLabel(&Line2, aStatus, 9.5f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());

		static CButtonContainer s_OfficialButton;
		const bool Busy = Online.IsLoading();
		if(DoButton_Menu(&s_OfficialButton, Busy ? Localize("Loading...") : Localize("Check profile"), 0, &Action, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.4f, MenuStyle::SurfaceElevated))
		{
			if(!Busy)
				Stats.LookupOfficial(Stats.PlayerNameForUi(), false);
		}
	}

	MainView.HSplitBottom(4.0f, &MainView, nullptr);
	MainView.HSplitTop(2.0f, nullptr, &MainView);

	// History section.
	MenuStyle::SectionLabel(Ui(), TextRender(), &MainView, Localize("HISTORY"));

	if(Stats.LoadedRunsMapId() != Summary.m_MapId)
		Stats.LoadRuns(Summary.m_MapId);
	const std::vector<SMapStatsRun> &Runs = Stats.Runs();

	static const float s_aHistoryFractions[5] = {0.17f, 0.16f, 0.11f, 0.20f, 0.36f};
	{
		CUIRect HeaderRow;
		MainView.HSplitTop(14.0f, &HeaderRow, &MainView);
		CUIRect SkinCol, Rest;
		HeaderRow.VSplitLeft(34.0f, &SkinCol, &Rest);
		CUIRect Cols[5];
		SplitColumns(Rest, s_aHistoryFractions, 5, Cols);
		static const char *s_apNames[5] = {"Time", "Difference", "Attempt", "Events", "Date"};
		TextRender()->TextColor(MenuStyle::TextMuted);
		for(int i = 0; i < 5; i++)
		{
			const int Align = i == 4 ? TEXTALIGN_MR : (i == 2 || i == 3 ? TEXTALIGN_MC : TEXTALIGN_ML);
			Ui()->DoLabel(&Cols[i], Localize(s_apNames[i]), 8.5f, Align);
		}
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}

	CUIRect HistoryFooter, HistoryArea;
	MainView.HSplitBottom(22.0f, &HistoryArea, &HistoryFooter);

	if(Runs.empty())
	{
		CUIRect Empty;
		HistoryArea.HSplitTop(24.0f, &Empty, &HistoryArea);
		TextRender()->TextColor(MenuStyle::TextMuted);
		Ui()->DoLabel(&Empty, Localize("No completions recorded for this map yet."), 10.5f, TEXTALIGN_ML);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
	}
	else
	{
		const float HistoryRowHeight = 34.0f;
		const int PageSize = std::max(1, (int)(HistoryArea.h / HistoryRowHeight));
		const int NumPages = std::max(1, ((int)Runs.size() + PageSize - 1) / PageSize);
		m_MapStatsHistoryPage = std::clamp(m_MapStatsHistoryPage, 0, NumPages - 1);
		const int Start = m_MapStatsHistoryPage * PageSize;
		const int End = std::min((int)Runs.size(), Start + PageSize);

		CUIRect ListCursor = HistoryArea;
		for(int i = Start; i < End; i++)
		{
			const SMapStatsRun &Run = Runs[i];
			CUIRect Row;
			ListCursor.HSplitTop(HistoryRowHeight, &Row, &ListCursor);
			if((i - Start) % 2 == 1)
				Row.Draw(MenuStyle::RowAlt, IGraphics::CORNER_ALL, 3.0f);

			CUIRect SkinCol, Rest;
			Row.VSplitLeft(34.0f, &SkinCol, &Rest);
			const CTeeRenderInfo TeeInfo = GetTeeRenderInfo(vec2(26.0f, 26.0f), Run.m_aSkin, Run.m_SkinUseCustomColor, Run.m_SkinColorBody, Run.m_SkinColorFeet);
			RenderTools()->RenderIdleTeeAtCenter(&TeeInfo, vec2(SkinCol.x + SkinCol.w * 0.5f, Row.y + Row.h * 0.5f), EMOTE_NORMAL);

			CUIRect Cols[5];
			SplitColumns(Rest, s_aHistoryFractions, 5, Cols);

			char aBuf[128];
			FormatTimeMs(Run.m_TimeMs, aBuf, sizeof(aBuf));
			if(Run.m_IsRecord)
				TextRender()->TextColor(MenuStyle::Success);
			Ui()->DoLabel(&Cols[0], aBuf, 11.5f, TEXTALIGN_ML);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			if(!Run.m_HasPreviousBest)
			{
				TextRender()->TextColor(MenuStyle::Success);
				Ui()->DoLabel(&Cols[1], Localize("first record"), 10.0f, TEXTALIGN_ML);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}
			else
			{
				FormatDiffMs(Run.m_DiffMs, aBuf, sizeof(aBuf));
				TextRender()->TextColor(DiffColor(Run.m_Result));
				Ui()->DoLabel(&Cols[1], aBuf, 10.5f, TEXTALIGN_ML);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
			}

			str_format(aBuf, sizeof(aBuf), "#%d", Run.m_Attempt);
			Ui()->DoLabel(&Cols[2], aBuf, 10.0f, TEXTALIGN_MC);
			str_format(aBuf, sizeof(aBuf), "F %d  D %d", Run.m_Freezes, Run.m_Deaths);
			TextRender()->TextColor(MenuStyle::TextSecondary);
			Ui()->DoLabel(&Cols[3], aBuf, 9.5f, TEXTALIGN_MC);
			TextRender()->TextColor(TextRender()->DefaultTextColor());

			char aDate[64];
			FormatDateTime(Run.m_FinishedAt, aDate, sizeof(aDate));
			TextRender()->TextColor(MenuStyle::TextSecondary);
			Ui()->DoLabel(&Cols[4], aDate, 9.5f, TEXTALIGN_MR);
			TextRender()->TextColor(TextRender()->DefaultTextColor());
		}
	}

	if(!Runs.empty())
	{
		const float HistoryRowHeight = 34.0f;
		const int PageSize = std::max(1, (int)(HistoryArea.h / HistoryRowHeight));
		const int NumPages = std::max(1, ((int)Runs.size() + PageSize - 1) / PageSize);
		CUIRect PageControls, Prev, Next;
		HistoryFooter.VSplitRight(160.0f, nullptr, &PageControls);
		static CButtonContainer s_PrevHistory;
		static CButtonContainer s_NextHistory;
		PageControls.VSplitLeft(54.0f, &Prev, &PageControls);
		PageControls.VSplitRight(54.0f, &PageControls, &Next);
		Prev.Margin(1.0f, &Prev);
		Next.Margin(1.0f, &Next);
		if(DoButton_Menu(&s_PrevHistory, Localize("Prev"), 0, &Prev, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.4f, MenuStyle::SurfaceElevated))
			m_MapStatsHistoryPage = std::max(0, m_MapStatsHistoryPage - 1);
		if(DoButton_Menu(&s_NextHistory, Localize("Next"), 0, &Next, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.4f, MenuStyle::SurfaceElevated))
			m_MapStatsHistoryPage = std::min(NumPages - 1, m_MapStatsHistoryPage + 1);
		char aPage[48];
		str_format(aPage, sizeof(aPage), "%d / %d", m_MapStatsHistoryPage + 1, NumPages);
		Ui()->DoLabel(&PageControls, aPage, 9.5f, TEXTALIGN_MC);
	}
}
