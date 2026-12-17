/* Saguas player stats: DDNet profiles through ddnet.org/players/?json2= and
 * KoG profiles through the public kog.tw JSON API. Also compares unfinished
 * maps between team members. */

#include "saguas_kog.h"

#include <base/str.h>

#include <engine/client.h>
#include <engine/http.h>
#include <engine/shared/config.h>
#include <engine/shared/json.h>

#include <game/client/gameclient.h>
#include <game/localization.h>

#include <algorithm>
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

	std::string Lower(std::string Text)
	{
		for(char &c : Text)
			c = (char)std::tolower((unsigned char)c);
		return Text;
	}

	void UrlEncode(const char *pInput, char *pOutput, size_t OutputSize)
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

std::string CSaguasKog::CacheKey(ESource Source, const char *pName)
{
	std::string Key = Source == ESource::KOG ? "k:" : "d:";
	std::string Name = pName != nullptr ? std::string(pName) : std::string();
	Trim(Name);
	Key += Lower(Name);
	return Key;
}

const CSaguasKog::SCacheEntry *CSaguasKog::FindCache(ESource Source, const char *pName) const
{
	const auto It = m_mCache.find(CacheKey(Source, pName));
	if(It == m_mCache.end())
		return nullptr;
	return &It->second;
}

const CSaguasKog::SProfile *CSaguasKog::CachedProfile(ESource Source, const char *pPlayer) const
{
	const SCacheEntry *pEntry = FindCache(Source, pPlayer);
	if(pEntry == nullptr || pEntry->m_Status != EStatus::DONE || !pEntry->m_Profile.m_Valid)
		return nullptr;
	return &pEntry->m_Profile;
}

bool CSaguasKog::IsQueued(ESource Source, const char *pName) const
{
	const std::string Key = CacheKey(Source, pName);
	if(m_HasJob && CacheKey(m_Job.m_Source, m_Job.m_Name.c_str()) == Key)
		return true;
	for(const SJob &Job : m_qJobs)
	{
		if(CacheKey(Job.m_Source, Job.m_Name.c_str()) == Key)
			return true;
	}
	return false;
}

void CSaguasKog::Enqueue(const std::string &Name, ESource Source, bool Individual, bool Force)
{
	SJob Job;
	Job.m_Name = Name;
	Job.m_Source = Source;
	Job.m_Individual = Individual;
	Job.m_Force = Force;
	m_qJobs.push_back(Job);
}

bool CSaguasKog::Search(const char *pPlayer)
{
	const ESource Source = g_Config.m_SgKogSource == 1 ? ESource::KOG : ESource::DDNET;
	std::string Player = pPlayer != nullptr ? std::string(pPlayer) : std::string();
	Trim(Player);
	if(Player.size() > 63)
		Player.resize(63);

	if(m_pRequest)
		m_pRequest->Abort();
	m_pRequest.reset();
	m_Stage = EStage::IDLE;
	m_HasJob = false;
	m_qJobs.clear();

	if(Player.empty())
	{
		m_Profile = SProfile{};
		m_Status = EStatus::EMPTY;
		UpdateStatusText();
		return false;
	}

	str_copy(m_aQuery, Player.c_str(), sizeof(m_aQuery));
	str_copy(g_Config.m_SgKogPlayer, Player.c_str(), sizeof(g_Config.m_SgKogPlayer));

	m_Profile = SProfile{};
	m_bRetried = false;
	m_Status = EStatus::LOADING;
	UpdateStatusText();

	Enqueue(Player, Source, true, true);
	PumpJobs();
	return true;
}

bool CSaguasKog::Refresh()
{
	if(g_Config.m_SgKogViewMode == 1)
	{
		TeamRefresh(true);
		return true;
	}
	const char *pName = g_Config.m_SgKogPlayer;
	if(pName[0] == '\0' && m_Profile.m_Valid)
		pName = m_Profile.m_aName;
	if(pName[0] == '\0')
		pName = Client()->PlayerName();
	return Search(pName);
}

void CSaguasKog::OnSourceChanged()
{
	TeamMarkDirty();
	if(g_Config.m_SgKogViewMode == 1)
		return;
	const char *pName = g_Config.m_SgKogPlayer;
	if(pName[0] == '\0' && m_Profile.m_Valid)
		pName = m_Profile.m_aName;
	if(pName[0] == '\0')
		pName = Client()->PlayerName();
	if(pName[0] != '\0')
		Search(pName);
}

void CSaguasKog::TeamMarkDirty()
{
	m_bTeamDirty = true;
	m_TeamReady = false;
	m_vCommonMaps.clear();
}

void CSaguasKog::TeamAdd(const char *pPlayer)
{
	if(pPlayer == nullptr)
		return;
	std::string Name = pPlayer;
	Trim(Name);
	if(Name.empty() || Name.size() > 63 || !str_utf8_check(Name.c_str()))
		return;
	if(m_vTeamPlayers.size() >= 12)
		return;
	const std::string LowerName = Lower(Name);
	for(const std::string &Existing : m_vTeamPlayers)
	{
		if(Lower(Existing) == LowerName)
			return;
	}
	m_vTeamPlayers.push_back(Name);
	TeamMarkDirty();
}

void CSaguasKog::TeamRemove(int Index)
{
	if(Index < 0 || Index >= (int)m_vTeamPlayers.size())
		return;
	m_vTeamPlayers.erase(m_vTeamPlayers.begin() + Index);
	TeamMarkDirty();
	if(m_vTeamPlayers.empty())
		m_vCommonMaps.clear();
}

void CSaguasKog::TeamClear()
{
	m_vTeamPlayers.clear();
	m_vCommonMaps.clear();
	TeamMarkDirty();
}

void CSaguasKog::TeamDetect()
{
	if(Client()->State() != IClient::STATE_ONLINE)
	{
		str_copy(m_aTeamStatus, Localize("Join a server to detect your team"), sizeof(m_aTeamStatus));
		return;
	}
	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	if(LocalId < 0 || LocalId >= MAX_CLIENTS)
		return;
	const int MyTeam = GameClient()->m_Teams.Team(LocalId);
	if(MyTeam == 0)
	{
		const char *pMyName = Client()->PlayerName();
		if(pMyName != nullptr && pMyName[0] != '\0')
			TeamAdd(pMyName);
		return;
	}
	m_vTeamPlayers.clear();
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(!GameClient()->m_aClients[i].m_Active || !GameClient()->m_Teams.SameTeam(LocalId, i))
			continue;
		const char *pName = GameClient()->m_aClients[i].m_aName;
		if(pName == nullptr || pName[0] == '\0')
			continue;
		const std::string Name = pName;
		bool Duplicate = false;
		for(const std::string &Existing : m_vTeamPlayers)
		{
			if(Lower(Existing) == Lower(Name))
			{
				Duplicate = true;
				break;
			}
		}
		if(!Duplicate && m_vTeamPlayers.size() < 12)
			m_vTeamPlayers.push_back(Name);
	}
	TeamMarkDirty();
}

void CSaguasKog::TeamRefresh(bool Force)
{
	const ESource Source = g_Config.m_SgKogSource == 1 ? ESource::KOG : ESource::DDNET;
	if(Force)
	{
		for(const std::string &Name : m_vTeamPlayers)
		{
			const auto It = m_mCache.find(CacheKey(Source, Name.c_str()));
			if(It != m_mCache.end())
				m_mCache.erase(It);
		}
	}
	TeamMarkDirty();
}

void CSaguasKog::PumpJobs()
{
	while(!m_HasJob && !m_qJobs.empty())
	{
		SJob Job = m_qJobs.front();
		m_qJobs.pop_front();
		if(!Job.m_Force)
		{
			const SCacheEntry *pEntry = FindCache(Job.m_Source, Job.m_Name.c_str());
			if(pEntry != nullptr)
			{
				if(Job.m_Individual)
				{
					if(pEntry->m_Status == EStatus::DONE && pEntry->m_Profile.m_Valid)
					{
						m_Profile = pEntry->m_Profile;
						m_Status = EStatus::DONE;
					}
					else
					{
						m_Profile = SProfile{};
						m_Status = pEntry->m_Status;
					}
					UpdateStatusText();
				}
				else if(pEntry->m_Status == EStatus::DONE)
				{
					m_bTeamDirty = true;
				}
				continue;
			}
		}
		StartJob(Job);
	}
}

void CSaguasKog::StartJob(const SJob &Job)
{
	m_Job = Job;
	m_HasJob = true;
	m_bRetried = false;
	if(Job.m_Source == ESource::KOG)
	{
		if(m_aCookie[0] != '\0' && m_aNonce[0] != '\0')
			StartApiRequest();
		else
			StartCookieRequest();
	}
	else
	{
		StartDdnetRequest();
	}
}

void CSaguasKog::StartDdnetRequest()
{
	m_pRequest.reset();
	m_Stage = EStage::IDLE;

	char aEncoded[256];
	UrlEncode(m_Job.m_Name.c_str(), aEncoded, sizeof(aEncoded));
	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "https://ddnet.org/players/?json2=%s", aEncoded);

	std::shared_ptr<IHttpRequest> pRequest = HttpGet(aUrl);
	pRequest->Timeout(CTimeout{10000, 15000, 500, 5});
	pRequest->MaxResponseSize(8 * 1024 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::FAILURE);
	GameClient()->Http()->Run(pRequest);

	m_pRequest = pRequest;
	m_Stage = EStage::DDNET;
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
	EscapeJson(aEscapedPlayer, sizeof(aEscapedPlayer), m_Job.m_Name.c_str());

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
		const char *pName = g_Config.m_SgKogPlayer;
		if(pName[0] == '\0')
			pName = Client()->PlayerName();
		if(pName != nullptr && pName[0] != '\0')
			Search(pName);
	}

	if(m_pRequest && m_pRequest->Done())
		HandleDone();

	PumpJobs();
	UpdateTeamState();
}

void CSaguasKog::HandleDone()
{
	if(m_pRequest == nullptr || !m_HasJob)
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

	if(Stage == EStage::DDNET)
	{
		if(pRequest->StatusCode() == 404)
		{
			CompleteJob(EStatus::NOT_FOUND, nullptr);
			return;
		}
		unsigned char *pData = nullptr;
		size_t DataSize = 0;
		pRequest->Result(&pData, &DataSize);
		SProfile Parsed;
		const EParseResult Result = pData != nullptr && DataSize > 0 ? ParseDdnet((const char *)pData, DataSize, &Parsed) : EParseResult::ERROR;
		if(Result == EParseResult::OK)
			CompleteJob(EStatus::DONE, &Parsed);
		else if(Result == EParseResult::NOT_FOUND)
			CompleteJob(EStatus::NOT_FOUND, nullptr);
		else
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
	const SJob Job = m_Job;
	m_HasJob = false;
	m_Stage = EStage::IDLE;
	m_pRequest.reset();
	m_bRetried = false;

	if(Status == EStatus::DONE && pProfile != nullptr)
	{
		SCacheEntry &Entry = m_mCache[CacheKey(Job.m_Source, Job.m_Name.c_str())];
		Entry.m_Profile = *pProfile;
		Entry.m_Status = EStatus::DONE;
		if(Job.m_Individual)
		{
			m_Profile = *pProfile;
			m_Status = EStatus::DONE;
			UpdateStatusText();
		}
		else
		{
			m_bTeamDirty = true;
		}
		return;
	}

	if(Job.m_Individual)
	{
		m_Profile = SProfile{};
		m_Status = Status;
		UpdateStatusText();
	}
	else
	{
		SCacheEntry &Entry = m_mCache[CacheKey(Job.m_Source, Job.m_Name.c_str())];
		Entry.m_Profile = SProfile{};
		Entry.m_Status = Status;
		m_bTeamDirty = true;
	}
}

void CSaguasKog::FailJob()
{
	if(m_HasJob && !m_bRetried)
	{
		m_bRetried = true;
		m_pRequest.reset();
		m_Stage = EStage::IDLE;
		if(m_Job.m_Source == ESource::KOG)
		{
			m_aCookie[0] = '\0';
			m_aNonce[0] = '\0';
			StartCookieRequest();
		}
		else
		{
			StartDdnetRequest();
		}
		return;
	}
	CompleteJob(EStatus::ERROR, nullptr);
}

CSaguasKog::EParseResult CSaguasKog::ParseDdnet(const char *pData, size_t DataSize, SProfile *pOut) const
{
	json_settings Settings{};
	char aError[256] = "";
	json_value *pRoot = JsonParseEx(&Settings, pData, DataSize, aError);
	if(pRoot == nullptr)
		return EParseResult::ERROR;

	EParseResult Result = EParseResult::ERROR;
	if(pRoot->type == json_object)
	{
		const char *pPlayer = JsonString(pRoot, "player");
		if(pPlayer == nullptr || pPlayer[0] == '\0')
		{
			Result = EParseResult::NOT_FOUND;
		}
		else
		{
			SProfile Prof;
			Prof.m_Source = ESource::DDNET;
			Prof.m_Valid = true;
			str_copy(Prof.m_aName, pPlayer, sizeof(Prof.m_aName));

			const json_value *pPoints = json_object_get(pRoot, "points");
			Prof.m_Rank = JsonInt(pPoints, "rank");
			Prof.m_Points = JsonInt(pPoints, "points");
			Prof.m_TotalPoints = JsonInt(pPoints, "total");
			const json_value *pTeamRank = json_object_get(pRoot, "team_rank");
			Prof.m_TeamRank = JsonInt(pTeamRank, "rank");
			Prof.m_TeamPoints = JsonInt(pTeamRank, "points");
			const char *pServer = JsonString(json_object_get(pRoot, "favorite_server"), "server");
			if(pServer != nullptr)
				str_copy(Prof.m_aCountry, pServer, sizeof(Prof.m_aCountry));

			const json_value *pTypes = json_object_get(pRoot, "types");
			if(pTypes != nullptr && pTypes->type == json_object)
			{
				for(unsigned int i = 0; i < pTypes->u.object.length && Prof.m_NumCategories < 16; i++)
				{
					const json_object_entry &Entry = pTypes->u.object.values[i];
					const json_value *pCat = Entry.value;
					if(pCat == nullptr || pCat->type != json_object || Entry.name == nullptr || Entry.name[0] == '\0')
						continue;
					const json_value *pCatPoints = json_object_get(pCat, "points");
					if(pCatPoints == nullptr || pCatPoints->type != json_object)
						continue;

					SCategory &Cat = Prof.m_aCategories[Prof.m_NumCategories];
					str_copy(Cat.m_aName, Entry.name, sizeof(Cat.m_aName));
					Cat.m_Points = JsonInt(pCatPoints, "points");
					Cat.m_Total = JsonInt(pCatPoints, "total");
					Cat.m_Rank = JsonInt(pCatPoints, "rank");
					Prof.m_NumCategories++;

					const json_value *pMaps = json_object_get(pCat, "maps");
					if(pMaps != nullptr && pMaps->type == json_object)
					{
						for(unsigned int m = 0; m < pMaps->u.object.length; m++)
						{
							const json_object_entry &MapEntry = pMaps->u.object.values[m];
							const json_value *pMap = MapEntry.value;
							if(pMap == nullptr || pMap->type != json_object || MapEntry.name == nullptr || MapEntry.name[0] == '\0')
								continue;
							const json_value *pFinishes = json_object_get(pMap, "finishes");
							if(pFinishes == nullptr || pFinishes->type != json_integer || pFinishes->u.integer > 0)
								continue;
							SMapEntry Unfinished;
							str_copy(Unfinished.m_aName, MapEntry.name, sizeof(Unfinished.m_aName));
							str_copy(Unfinished.m_aCategory, Cat.m_aName, sizeof(Unfinished.m_aCategory));
							Unfinished.m_Points = JsonInt(pMap, "points");
							Prof.m_vUnfinished.push_back(Unfinished);
						}
					}
				}
			}

			const json_value *pFinishes = json_object_get(pRoot, "last_finishes");
			if(pFinishes != nullptr && pFinishes->type == json_array)
			{
				const int Count = json_array_length(pFinishes);
				for(int i = 0; i < Count && Prof.m_NumFinishes < 12; i++)
				{
					const json_value *pEntry = json_array_get(pFinishes, i);
					if(pEntry == nullptr || pEntry->type != json_object)
						continue;
					const char *pMap = JsonString(pEntry, "map");
					const char *pType = JsonString(pEntry, "type");
					if(pMap == nullptr || pMap[0] == '\0')
						continue;
					SFinish &Finish = Prof.m_aFinishes[Prof.m_NumFinishes];
					str_copy(Finish.m_aMap, pMap, sizeof(Finish.m_aMap));
					if(pType != nullptr)
						str_copy(Finish.m_aType, pType, sizeof(Finish.m_aType));
					Finish.m_Time = (float)JsonDouble(pEntry, "time");
					Prof.m_NumFinishes++;
				}
			}

			const json_value *pPartners = json_object_get(pRoot, "favorite_partners");
			if(pPartners != nullptr && pPartners->type == json_array)
			{
				const int Count = json_array_length(pPartners);
				for(int i = 0; i < Count && Prof.m_NumTeammates < 10; i++)
				{
					const json_value *pEntry = json_array_get(pPartners, i);
					const char *pName = JsonString(pEntry, "name");
					if(pName == nullptr || pName[0] == '\0')
						continue;
					STeammate &Teammate = Prof.m_aTeammates[Prof.m_NumTeammates];
					str_copy(Teammate.m_aName, pName, sizeof(Teammate.m_aName));
					Teammate.m_Finishes = JsonInt(pEntry, "finishes");
					Prof.m_NumTeammates++;
				}
			}

			*pOut = Prof;
			Result = EParseResult::OK;
		}
	}

	json_value_free(pRoot);
	return Result;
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
					Prof.m_Source = ESource::KOG;
					Prof.m_Valid = true;
					str_copy(Prof.m_aName, pName, sizeof(Prof.m_aName));
					Prof.m_Rank = JsonInt(pPoints, "Rank");
					Prof.m_Points = JsonInt(pPoints, "TPoints");
					Prof.m_FixedPoints = JsonInt(pPoints, "Points");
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
						Prof.m_aCategories[i].m_Rank = 0;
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

					const json_value *pUnfinished = json_object_get(pPlayer, "unfinishedMaps");
					if(pUnfinished != nullptr && pUnfinished->type == json_array)
					{
						const int Count = json_array_length(pUnfinished);
						Prof.m_vUnfinished.reserve(Count);
						for(int i = 0; i < Count; i++)
						{
							const json_value *pEntry = json_array_get(pUnfinished, i);
							const char *pMap = JsonString(pEntry, "Map");
							if(pMap == nullptr || pMap[0] == '\0')
								continue;
							SMapEntry Unfinished;
							str_copy(Unfinished.m_aName, pMap, sizeof(Unfinished.m_aName));
							Prof.m_vUnfinished.push_back(Unfinished);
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

void CSaguasKog::UpdateTeamState()
{
	if(!m_bTeamDirty)
		return;

	const ESource Source = g_Config.m_SgKogSource == 1 ? ESource::KOG : ESource::DDNET;
	m_TeamReady = false;
	m_vCommonMaps.clear();

	if(m_vTeamPlayers.empty())
	{
		str_copy(m_aTeamStatus, Localize("Add players to compare unfinished maps"), sizeof(m_aTeamStatus));
		m_bTeamDirty = false;
		return;
	}

	for(const std::string &Name : m_vTeamPlayers)
	{
		const SCacheEntry *pEntry = FindCache(Source, Name.c_str());
		if(pEntry == nullptr)
		{
			str_format(m_aTeamStatus, sizeof(m_aTeamStatus), Localize("Loading profile of '%s'..."), Name.c_str());
			if(!IsQueued(Source, Name.c_str()))
				Enqueue(Name, Source, false, false);
			return;
		}
		if(pEntry->m_Status == EStatus::NOT_FOUND)
		{
			str_format(m_aTeamStatus, sizeof(m_aTeamStatus), Localize("Player '%s' not found"), Name.c_str());
			m_bTeamDirty = false;
			return;
		}
		if(pEntry->m_Status != EStatus::DONE || !pEntry->m_Profile.m_Valid)
		{
			str_format(m_aTeamStatus, sizeof(m_aTeamStatus), Localize("Failed to load '%s'. Press Reload."), Name.c_str());
			m_bTeamDirty = false;
			return;
		}
	}

	ComputeTeamCommon();
	m_TeamReady = true;
	m_bTeamDirty = false;
	if(m_vCommonMaps.empty())
		str_copy(m_aTeamStatus, Localize("No common unfinished maps found"), sizeof(m_aTeamStatus));
	else
		str_format(m_aTeamStatus, sizeof(m_aTeamStatus), Localize("%d common unfinished maps"), (int)m_vCommonMaps.size());
}

void CSaguasKog::ComputeTeamCommon()
{
	m_vCommonMaps.clear();
	if(m_vTeamPlayers.empty())
		return;

	const ESource Source = g_Config.m_SgKogSource == 1 ? ESource::KOG : ESource::DDNET;
	const int TeamSize = (int)m_vTeamPlayers.size();

	std::map<std::string, int> Counts;
	std::map<std::string, SMapEntry> Meta;
	for(const std::string &Name : m_vTeamPlayers)
	{
		const SProfile *pProfile = CachedProfile(Source, Name.c_str());
		if(pProfile == nullptr)
			continue;
		for(const SMapEntry &Map : pProfile->m_vUnfinished)
		{
			const std::string Key = Lower(Map.m_aName);
			auto It = Counts.find(Key);
			if(It == Counts.end())
			{
				Counts.emplace(Key, 1);
				Meta.emplace(Key, Map);
			}
			else
			{
				It->second++;
				SMapEntry &MetaEntry = Meta[Key];
				if(MetaEntry.m_aCategory[0] == '\0' && Map.m_aCategory[0] != '\0')
					str_copy(MetaEntry.m_aCategory, Map.m_aCategory, sizeof(MetaEntry.m_aCategory));
				if(MetaEntry.m_Points == 0 && Map.m_Points > 0)
					MetaEntry.m_Points = Map.m_Points;
			}
		}
	}

	for(const auto &Pair : Counts)
	{
		if(Pair.second != TeamSize)
			continue;
		const SMapEntry &Entry = Meta[Pair.first];
		SMapEntry Copy;
		str_copy(Copy.m_aName, Entry.m_aName, sizeof(Copy.m_aName));
		str_copy(Copy.m_aCategory, Entry.m_aCategory, sizeof(Copy.m_aCategory));
		Copy.m_Points = Entry.m_Points;
		m_vCommonMaps.push_back(Copy);
	}

	std::sort(m_vCommonMaps.begin(), m_vCommonMaps.end(), [](const SMapEntry &A, const SMapEntry &B) {
		return str_comp_nocase(A.m_aName, B.m_aName) < 0;
	});
}
