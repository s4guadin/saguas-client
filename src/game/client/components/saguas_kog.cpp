/* Saguas KoG stats: fetch public kog.tw player stats through its JSON API. */

#include "saguas_kog.h"

#include <base/str.h>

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

	int JsonInt(const json_value *pObject, const char *pKey)
	{
		if(pObject == nullptr || pObject->type != json_object)
			return 0;
		const json_value *pValue = json_object_get(pObject, pKey);
		if(pValue == nullptr || pValue->type != json_integer)
			return 0;
		return (int)pValue->u.integer;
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

	if(m_pRequest)
		m_pRequest->Abort();
	m_pRequest.reset();
	m_Stage = EStage::IDLE;

	if(Player.empty())
	{
		ResetResult();
		m_Status = EStatus::EMPTY;
		UpdateStatusText();
		return false;
	}

	str_copy(m_aQuery, Player.c_str(), sizeof(m_aQuery));
	str_copy(g_Config.m_SgKogPlayer, Player.c_str(), sizeof(g_Config.m_SgKogPlayer));

	ResetResult();
	m_bRetried = false;
	m_Status = EStatus::LOADING;
	UpdateStatusText();

	if(m_aCookie[0] != '\0' && m_aNonce[0] != '\0')
		StartApiRequest();
	else
		StartCookieRequest();
	return true;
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
	EscapeJson(aEscapedPlayer, sizeof(aEscapedPlayer), m_aQuery);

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
	if(!m_StartupAttempted)
	{
		m_StartupAttempted = true;
		if(g_Config.m_SgKogPlayer[0] != '\0')
			Search(g_Config.m_SgKogPlayer);
	}

	if(!m_pRequest || !m_pRequest->Done())
		return;

	std::shared_ptr<IHttpRequest> pRequest = m_pRequest;
	m_pRequest.reset();
	const EStage Stage = m_Stage;
	m_Stage = EStage::IDLE;

	const auto RetryOrError = [this]() {
		if(!m_bRetried)
		{
			m_bRetried = true;
			m_aCookie[0] = '\0';
			m_aNonce[0] = '\0';
			StartCookieRequest();
			return;
		}
		m_Status = EStatus::ERROR;
		UpdateStatusText();
	};

	if(pRequest->State() != EHttpState::DONE)
	{
		RetryOrError();
		return;
	}

	if(Stage == EStage::COOKIE)
	{
		const char *pCookie = pRequest->ResultCookie();
		if(pCookie == nullptr || pCookie[0] == '\0')
		{
			RetryOrError();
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
			RetryOrError();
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
		const bool Parsed = pData != nullptr && DataSize > 0 && ParseApi((const char *)pData, DataSize);
		if(!Parsed)
		{
			RetryOrError();
			return;
		}
		m_bRetried = false;
	}
}

bool CSaguasKog::ParseApi(const char *pData, size_t DataSize)
{
	json_settings Settings{};
	char aError[256] = "";
	json_value *pRoot = JsonParseEx(&Settings, pData, DataSize, aError);
	if(pRoot == nullptr)
		return false;

	bool Success = false;
	const json_value *pStatus = json_object_get(pRoot, "status");
	const json_value *pDataValue = json_object_get(pRoot, "data");
	if(pStatus != nullptr && pStatus->type == json_integer && pStatus->u.integer == 200 && pDataValue != nullptr)
	{
		if(pDataValue->type == json_array && json_array_length(pDataValue) == 0)
		{
			ResetResult();
			m_Status = EStatus::NOT_FOUND;
			UpdateStatusText();
			Success = true;
		}
		else if(pDataValue->type == json_string)
		{
			const char *pInner = json_string_get(pDataValue);
			json_value *pPlayer = pInner != nullptr ? JsonParse(pInner, str_length(pInner)) : nullptr;
			if(pPlayer != nullptr)
			{
				ResetResult();
				const json_value *pPoints = json_object_get(pPlayer, "points");
				const char *pName = JsonString(pPoints, "Name");
				if(pName != nullptr && pName[0] != '\0')
				{
					str_copy(m_aName, pName, sizeof(m_aName));
					m_Rank = JsonInt(pPoints, "Rank");
					m_Points = JsonInt(pPoints, "TPoints");
					m_FixedPoints = JsonInt(pPoints, "Points");
					m_SeasonPoints = JsonInt(pPoints, "Seasonpoints");

					static const char *s_apFinishedKeys[7] = {"fin_sol", "fin_main", "fin_mn", "fin_hrd", "fin_ins", "fin_ext", "fin_mod"};
					static const char *s_apTotalKeys[7] = {"sol_maps", "easy_maps", "main_maps", "hard_maps", "ins_maps", "ext_maps", "mod_maps"};
					for(int i = 0; i < 7; i++)
					{
						m_aDifficulties[i].m_Finished = JsonInt(pPlayer, s_apFinishedKeys[i]);
						m_aDifficulties[i].m_Total = JsonInt(pPlayer, s_apTotalKeys[i]);
					}

					const json_value *pTeammates = json_object_get(pPlayer, "lastteammates");
					if(pTeammates != nullptr && pTeammates->type == json_array)
					{
						const int Count = json_array_length(pTeammates);
						for(int i = 0; i < Count && m_NumTeammates < 10; i++)
						{
							const json_value *pEntry = json_array_get(pTeammates, i);
							const char *pTeammateName = JsonString(pEntry, "Namee");
							if(pTeammateName == nullptr || pTeammateName[0] == '\0')
								continue;
							str_copy(m_aTeammates[m_NumTeammates].m_aName, pTeammateName, sizeof(m_aTeammates[m_NumTeammates].m_aName));
							m_aTeammates[m_NumTeammates].m_Finishes = JsonInt(pEntry, "finishesnumber");
							m_NumTeammates++;
						}
					}

					m_Status = EStatus::DONE;
					UpdateStatusText();
					Success = true;
				}
				json_value_free(pPlayer);
			}
		}
	}

	json_value_free(pRoot);
	return Success;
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

void CSaguasKog::ResetResult()
{
	m_aName[0] = '\0';
	m_Rank = 0;
	m_Points = 0;
	m_FixedPoints = 0;
	m_SeasonPoints = 0;
	for(SDifficulty &Difficulty : m_aDifficulties)
		Difficulty = SDifficulty{};
	for(STeammate &Teammate : m_aTeammates)
		Teammate = STeammate{};
	m_NumTeammates = 0;
}
