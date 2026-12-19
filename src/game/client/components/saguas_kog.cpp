/* Saguas player stats: KoG profiles through the public kog.tw JSON API. */

#include "saguas_kog.h"

#include <base/str.h>

#include <engine/client.h>
#include <engine/http.h>
#include <engine/shared/config.h>
#include <engine/shared/json.h>

#include <game/client/gameclient.h>
#include <game/localization.h>

#include <cctype>
#include <string>

namespace
{
	void Trim(std::string &Text)
	{
		size_t Start = 0;
		while(Start < Text.size() && std::isspace((unsigned char)Text[Start]))
			Start++;
		size_t End = Text.size();
		while(End > Start && std::isspace((unsigned char)Text[End - 1]))
			End--;
		Text = Text.substr(Start, End - Start);
	}

	int JsonInt(const json_value *pObject, const char *pKey, int Default = 0)
	{
		if(pObject == nullptr || pObject->type != json_object)
			return Default;
		const json_value *pValue = json_object_get(pObject, pKey);
		if(pValue == nullptr || pValue->type != json_integer)
			return Default;
		return (int)pValue->u.integer;
	}

	int64_t JsonInt64(const json_value *pObject, const char *pKey, int64_t Default = 0)
	{
		if(pObject == nullptr || pObject->type != json_object)
			return Default;
		const json_value *pValue = json_object_get(pObject, pKey);
		if(pValue == nullptr || pValue->type != json_integer)
			return Default;
		return (int64_t)pValue->u.integer;
	}

	double JsonDouble(const json_value *pObject, const char *pKey, double Default = 0.0)
	{
		if(pObject == nullptr || pObject->type != json_object)
			return Default;
		const json_value *pValue = json_object_get(pObject, pKey);
		if(pValue == nullptr)
			return Default;
		if(pValue->type == json_double)
			return pValue->u.dbl;
		if(pValue->type == json_integer)
			return (double)pValue->u.integer;
		return Default;
	}

	const char *JsonString(const json_value *pObject, const char *pKey)
	{
		if(pObject == nullptr || pObject->type != json_object)
			return nullptr;
		const json_value *pValue = json_object_get(pObject, pKey);
		if(pValue == nullptr || pValue->type != json_string)
			return nullptr;
		return json_string_get(pValue);
	}

	// Top 12 entries sorted by timestamp string descending (YYYY-MM-DD HH:MM:SS).
	struct SKogFinishEntry
	{
		const char *m_pTS = "";
		int m_Index = 0;
	};
} // namespace

CSaguasKog::~CSaguasKog()
{
	if(m_pRequest)
		m_pRequest->Abort();
	m_pRequest.reset();
}

bool CSaguasKog::Search(const char *pPlayer)
{
	std::string Player = pPlayer != nullptr ? std::string(pPlayer) : std::string();
	Trim(Player);
	if(Player.size() > 63)
		Player.resize(63);

	if(m_pRequest)
		m_pRequest->Abort();
	m_pRequest.reset();
	m_Stage = EStage::IDLE;

	if(Player.empty())
	{
		m_Profile = SProfile{};
		m_Status = EStatus::EMPTY;
		UpdateStatusText();
		return false;
	}

	str_copy(m_aQuery, Player.c_str(), sizeof(m_aQuery));
	if(m_RememberSearch)
		str_copy(g_Config.m_SgKogPlayer, Player.c_str(), sizeof(g_Config.m_SgKogPlayer));

	m_Profile = SProfile{};
	m_bRetried = false;
	m_Status = EStatus::LOADING;
	UpdateStatusText();

	m_JobName = Player;
	StartJob();
	return true;
}

bool CSaguasKog::Refresh()
{
	const char *pName = g_Config.m_SgKogPlayer;
	if(pName[0] == '\0' && m_Profile.m_Valid)
		pName = m_Profile.m_aName;
	if(pName[0] == '\0')
		pName = Client()->PlayerName();
	return Search(pName);
}

void CSaguasKog::StartJob()
{
	if(m_aCookie[0] != '\0' && m_aNonce[0] != '\0')
		StartApiRequest();
	else
		StartCookieRequest();
}

void CSaguasKog::StartCookieRequest()
{
	m_pRequest.reset();
	m_Stage = EStage::IDLE;
	m_aNonce[0] = '\0';

	std::shared_ptr<IHttpRequest> pRequest = HttpGet("https://kog.tw/");
	pRequest->Timeout(CTimeout{10000, 15000, 500, 5});
	pRequest->MaxResponseSize(256 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::FAILURE);
	GameClient()->Http()->Run(pRequest);

	m_pRequest = pRequest;
	m_Stage = EStage::COOKIE;
}

void CSaguasKog::StartCsrfRequest()
{
	m_pRequest.reset();
	m_Stage = EStage::IDLE;

	std::shared_ptr<IHttpRequest> pRequest = HttpGet("https://kog.tw/api.php?type=csrf-token");
	pRequest->Timeout(CTimeout{10000, 15000, 500, 5});
	pRequest->MaxResponseSize(64 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::FAILURE);
	if(m_aCookie[0] != '\0')
	{
		char aCookie[600];
		str_format(aCookie, sizeof(aCookie), "Cookie: %s", m_aCookie);
		pRequest->Header(aCookie);
	}
	GameClient()->Http()->Run(pRequest);

	m_pRequest = pRequest;
	m_Stage = EStage::CSRF;
}

void CSaguasKog::StartApiRequest()
{
	m_pRequest.reset();
	m_Stage = EStage::IDLE;

	char aEscapedPlayer[256];
	EscapeJson(aEscapedPlayer, sizeof(aEscapedPlayer), m_JobName.c_str());

	char aBody[512];
	str_format(aBody, sizeof(aBody),
		"{\"nonce\":\"%s\",\"type\":\"players\",\"player\":\"%s\",\"tz\":\"America/Sao_Paulo\"}",
		m_aNonce, aEscapedPlayer);

	std::shared_ptr<IHttpRequest> pRequest = HttpPostJson("https://kog.tw/api.php", aBody);
	pRequest->Timeout(CTimeout{10000, 20000, 500, 5});
	pRequest->MaxResponseSize(2 * 1024 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::FAILURE);
	if(m_aCookie[0] != '\0')
	{
		char aCookie[600];
		str_format(aCookie, sizeof(aCookie), "Cookie: %s", m_aCookie);
		pRequest->Header(aCookie);
	}
	GameClient()->Http()->Run(pRequest);

	m_pRequest = pRequest;
	m_Stage = EStage::API;
}

void CSaguasKog::OnUpdate()
{
	if(m_RememberSearch && !m_StartupAttempted)
	{
		m_StartupAttempted = true;
		const char *pName = g_Config.m_SgKogPlayer;
		if(pName[0] == '\0')
			pName = Client()->PlayerName();
		if(pName != nullptr && pName[0] != '\0')
			Search(pName);
	}

	if(m_pRequest && m_pRequest->Done())
		HandleDone();
}

void CSaguasKog::HandleDone()
{
	if(m_pRequest == nullptr)
		return;

	std::shared_ptr<IHttpRequest> pRequest = m_pRequest;
	m_pRequest.reset();
	const EStage Stage = m_Stage;
	m_Stage = EStage::IDLE;

	if(pRequest->State() != EHttpState::DONE)
	{
		FailJob();
		return;
	}

	if(Stage == EStage::COOKIE)
	{
		const char *pCookie = pRequest->ResultCookie();
		if(pCookie == nullptr || pCookie[0] == '\0')
		{
			FailJob();
			return;
		}
		str_copy(m_aCookie, pCookie, sizeof(m_aCookie));
		StartCsrfRequest();
		return;
	}

	if(Stage == EStage::CSRF)
	{
		const char *pNewCookie = pRequest->ResultCookie();
		if(pNewCookie != nullptr && pNewCookie[0] != '\0')
			str_copy(m_aCookie, pNewCookie, sizeof(m_aCookie));

		json_value *pJson = pRequest->ResultJson();
		const char *pNonce = pJson != nullptr ? JsonString(pJson, "nonce") : nullptr;
		if(pNonce != nullptr && pNonce[0] != '\0')
			str_copy(m_aNonce, pNonce, sizeof(m_aNonce));
		if(pJson != nullptr)
			json_value_free(pJson);

		if(m_aNonce[0] == '\0')
		{
			FailJob();
			return;
		}
		StartApiRequest();
		return;
	}

	if(Stage == EStage::API)
	{
		unsigned char *pData = nullptr;
		size_t DataSize = 0;
		pRequest->Result(&pData, &DataSize);
		SProfile Parsed;
		const EParseResult Result = pData != nullptr && DataSize > 0 ? ParseKog((const char *)pData, DataSize, &Parsed) : EParseResult::ERROR;
		if(Result == EParseResult::OK)
			CompleteJob(EStatus::DONE, &Parsed);
		else if(Result == EParseResult::NOT_FOUND)
			CompleteJob(EStatus::NOT_FOUND, nullptr);
		else
			FailJob();
		return;
	}

	FailJob();
}

void CSaguasKog::CompleteJob(EStatus Status, const SProfile *pProfile)
{
	m_Stage = EStage::IDLE;
	m_pRequest.reset();
	m_bRetried = false;

	if(Status == EStatus::DONE && pProfile != nullptr)
	{
		m_Profile = *pProfile;
		m_Status = EStatus::DONE;
	}
	else
	{
		m_Profile = SProfile{};
		m_Status = Status;
	}
	UpdateStatusText();
}

void CSaguasKog::FailJob()
{
	if(!m_bRetried)
	{
		m_bRetried = true;
		m_pRequest.reset();
		m_Stage = EStage::IDLE;
		m_aCookie[0] = '\0';
		m_aNonce[0] = '\0';
		StartCookieRequest();
		return;
	}
	CompleteJob(EStatus::ERROR, nullptr);
}

CSaguasKog::EParseResult CSaguasKog::ParseKog(const char *pData, size_t DataSize, SProfile *pOut) const
{
	json_settings Settings{};
	char aError[256] = "";
	json_value *pRoot = JsonParseEx(&Settings, pData, DataSize, aError);
	if(pRoot == nullptr)
		return EParseResult::ERROR;

	EParseResult Result = EParseResult::ERROR;
	const json_value *pStatus = json_object_get(pRoot, "status");
	const json_value *pDataValue = json_object_get(pRoot, "data");
	if(pStatus != nullptr && pStatus->type == json_integer && pStatus->u.integer == 200 && pDataValue != nullptr)
	{
		if(pDataValue->type == json_array)
		{
			Result = json_array_length(pDataValue) == 0 ? EParseResult::NOT_FOUND : EParseResult::ERROR;
		}
		else if(pDataValue->type == json_string)
		{
			const char *pInner = json_string_get(pDataValue);
			json_value *pPlayer = pInner != nullptr ? JsonParse(pInner, str_length(pInner)) : nullptr;
			if(pPlayer != nullptr)
			{
				const json_value *pPoints = json_object_get(pPlayer, "points");
				const char *pName = JsonString(pPoints, "Name");
				if(pName != nullptr && pName[0] != '\0')
				{
					SProfile Prof;
					Prof.m_Valid = true;
					str_copy(Prof.m_aName, pName, sizeof(Prof.m_aName));
					Prof.m_Rank = JsonInt(pPoints, "Rank");
					Prof.m_Points = JsonInt(pPoints, "TPoints");
					Prof.m_SeasonPoints = JsonInt(pPoints, "Seasonpoints");
					Prof.m_PvPPoints = JsonDouble(pPoints, "PvPpoints");
					Prof.m_TimeWasted = JsonInt64(pPlayer, "time_wasted");

					static const char *s_apFinishedKeys[7] = {"fin_sol", "fin_main", "fin_mn", "fin_hrd", "fin_ins", "fin_ext", "fin_mod"};
					static const char *s_apTotalKeys[7] = {"sol_maps", "easy_maps", "main_maps", "hard_maps", "ins_maps", "ext_maps", "mod_maps"};
					static const char *s_apNames[7] = {"Sol", "Easy", "Main", "Hard", "Ins", "Ext", "Mod"};
					Prof.m_NumCategories = 7;
					for(int i = 0; i < 7; i++)
					{
						str_copy(Prof.m_aCategories[i].m_aName, s_apNames[i], sizeof(Prof.m_aCategories[i].m_aName));
						Prof.m_aCategories[i].m_Points = JsonInt(pPlayer, s_apFinishedKeys[i]);
						Prof.m_aCategories[i].m_Total = JsonInt(pPlayer, s_apTotalKeys[i]);
					}

					const json_value *pTeammates = json_object_get(pPlayer, "lastteammates");
					if(pTeammates != nullptr && pTeammates->type == json_array)
					{
						const int Count = json_array_length(pTeammates);
						for(int i = 0; i < Count && Prof.m_NumTeammates < 10; i++)
						{
							const json_value *pEntry = json_array_get(pTeammates, i);
							const char *pTeammateName = JsonString(pEntry, "Namee");
							if(pTeammateName == nullptr || pTeammateName[0] == '\0')
								continue;
							STeammate &Teammate = Prof.m_aTeammates[Prof.m_NumTeammates];
							str_copy(Teammate.m_aName, pTeammateName, sizeof(Teammate.m_aName));
							Teammate.m_Finishes = JsonInt(pEntry, "finishesnumber");
							Prof.m_NumTeammates++;
						}
					}

					const json_value *pMaps = json_object_get(pPlayer, "mapsFinished");
					if(pMaps != nullptr && pMaps->type == json_array)
					{
						const int Count = json_array_length(pMaps);
						Prof.m_MapsFinished = Count;
						SKogFinishEntry aTop[12];
						int NumTop = 0;
						for(int i = 0; i < Count; i++)
						{
							const json_value *pEntry = json_array_get(pMaps, i);
							if(pEntry == nullptr || pEntry->type != json_object)
								continue;
							const char *pMap = JsonString(pEntry, "Map");
							if(pMap == nullptr || pMap[0] == '\0')
								continue;
							const char *pTS = JsonString(pEntry, "TS");
							if(pTS == nullptr)
								pTS = "";
							int Pos = NumTop;
							while(Pos > 0 && str_comp(aTop[Pos - 1].m_pTS, pTS) < 0)
								Pos--;
							if(Pos >= 12)
								continue;
							if(NumTop < 12)
								NumTop++;
							for(int k = NumTop - 1; k > Pos; k--)
								aTop[k] = aTop[k - 1];
							aTop[Pos].m_pTS = pTS;
							aTop[Pos].m_Index = i;
						}
						for(int k = 0; k < NumTop; k++)
						{
							const json_value *pEntry = json_array_get(pMaps, aTop[k].m_Index);
							const char *pMap = JsonString(pEntry, "Map");
							if(pMap == nullptr || pMap[0] == '\0')
								continue;
							SFinish &Finish = Prof.m_aFinishes[Prof.m_NumFinishes];
							str_copy(Finish.m_aMap, pMap, sizeof(Finish.m_aMap));
							Finish.m_Time = (float)JsonDouble(pEntry, "T");
							Finish.m_Count = JsonInt(pEntry, "count");
							Prof.m_NumFinishes++;
						}
					}

					*pOut = Prof;
					Result = EParseResult::OK;
				}
				json_value_free(pPlayer);
			}
		}
	}

	json_value_free(pRoot);
	return Result;
}

void CSaguasKog::UpdateStatusText()
{
	switch(m_Status)
	{
	case EStatus::LOADING:
		str_format(m_aStatusText, sizeof(m_aStatusText), Localize("Loading %s..."), m_aQuery);
		break;
	case EStatus::NOT_FOUND:
		str_format(m_aStatusText, sizeof(m_aStatusText), Localize("Player '%s' not found"), m_aQuery);
		break;
	case EStatus::ERROR:
		str_copy(m_aStatusText, Localize("Search failed. Try again."));
		break;
	case EStatus::EMPTY:
		str_copy(m_aStatusText, Localize("Enter a player name"));
		break;
	case EStatus::IDLE:
	case EStatus::DONE:
	default:
		m_aStatusText[0] = '\0';
		break;
	}
}
