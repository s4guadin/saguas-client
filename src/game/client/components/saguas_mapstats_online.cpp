/* Saguas MAP STATS: optional official DDNet player profile lookup.
 * Uses the verified public endpoint https://ddnet.org/players/?json2=<player>.
 * Runs asynchronously through the engine HTTP queue, caches results and never
 * touches the gameplay loop or local records. */

#include "saguas_mapstats_online.h"

#include <base/str.h>
#include <base/time.h>

#include <engine/http.h>
#include <engine/shared/json.h>

#include <cctype>
#include <cstring>
#include <ctime>

namespace
{
	void TrimName(char *pBuf, size_t BufSize)
	{
		if(pBuf == nullptr || BufSize == 0)
			return;
		char *pStart = pBuf;
		while(*pStart != '\0' && std::isspace((unsigned char)*pStart))
			pStart++;
		if(pStart != pBuf)
			memmove(pBuf, pStart, strlen(pStart) + 1);
		size_t Len = strlen(pBuf);
		while(Len > 0 && std::isspace((unsigned char)pBuf[Len - 1]))
			pBuf[--Len] = '\0';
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

	int JsonIntField(const json_value *pObject, const char *pKey)
	{
		if(pObject == nullptr || pObject->type != json_object)
			return 0;
		const json_value *pValue = json_object_get(pObject, pKey);
		if(pValue == nullptr || pValue->type != json_integer)
			return 0;
		return (int)pValue->u.integer;
	}

	const char *JsonStringField(const json_value *pObject, const char *pKey)
	{
		if(pObject == nullptr || pObject->type != json_object)
			return nullptr;
		const json_value *pValue = json_object_get(pObject, pKey);
		if(pValue == nullptr || pValue->type != json_string)
			return nullptr;
		return json_string_get(pValue);
	}
} // namespace

CSaguasMapStatsOnline::~CSaguasMapStatsOnline()
{
	Abort();
}

void CSaguasMapStatsOnline::SetStatus(EStatus Status, const char *pText)
{
	m_Status = Status;
	str_copy(m_aStatusText, pText != nullptr ? pText : "", sizeof(m_aStatusText));
}

void CSaguasMapStatsOnline::Abort()
{
	if(m_pRequest)
		m_pRequest->Abort();
	m_pRequest.reset();
}

void CSaguasMapStatsOnline::Reset()
{
	Abort();
	m_aQuery[0] = '\0';
	m_Profile = SMapStatsOnlineCache{};
	m_NewResult = false;
	SetStatus(EStatus::IDLE, "");
}

bool CSaguasMapStatsOnline::Fetch(const char *pPlayer, IHttp *pHttp)
{
	Abort();
	m_NewResult = false;
	m_aQuery[0] = '\0';

	if(pHttp == nullptr)
	{
		SetStatus(EStatus::ERROR, "HTTP unavailable. Local statistics are unaffected.");
		return false;
	}
	if(pPlayer == nullptr)
	{
		SetStatus(EStatus::ERROR, "Player name unavailable.");
		return false;
	}
	char aName[64];
	str_copy(aName, pPlayer, sizeof(aName));
	TrimName(aName, sizeof(aName));
	if(aName[0] == '\0')
	{
		SetStatus(EStatus::ERROR, "Enter a player name first.");
		return false;
	}

	str_copy(m_aQuery, aName, sizeof(m_aQuery));
	char aEncoded[256];
	UrlEncode(aName, aEncoded, sizeof(aEncoded));
	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "https://ddnet.org/players/?json2=%s", aEncoded);

	std::shared_ptr<IHttpRequest> pRequest = HttpGet(aUrl);
	pRequest->Timeout(CTimeout{10000, 15000, 500, 5});
	pRequest->MaxResponseSize(8 * 1024 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::FAILURE);
	pHttp->Run(pRequest);

	m_pRequest = pRequest;
	SetStatus(EStatus::LOADING, "Checking official DDNet profile...");
	return true;
}

void CSaguasMapStatsOnline::SetCached(const SMapStatsOnlineCache &Entry)
{
	Abort();
	m_Profile = Entry;
	m_NewResult = false;
	str_copy(m_aQuery, Entry.m_aPlayer, sizeof(m_aQuery));
	SetStatus(EStatus::DONE, "Official DDNet profile loaded from cache.");
}

bool CSaguasMapStatsOnline::ConsumeResult(SMapStatsOnlineCache *pOut)
{
	if(!m_NewResult || pOut == nullptr)
		return false;
	*pOut = m_Profile;
	m_NewResult = false;
	return true;
}

void CSaguasMapStatsOnline::OnUpdate()
{
	if(!m_pRequest || !m_pRequest->Done())
		return;

	std::shared_ptr<IHttpRequest> pRequest = m_pRequest;
	m_pRequest.reset();

	if(pRequest->State() != EHttpState::DONE)
	{
		SetStatus(EStatus::ERROR, "Official lookup failed. Local statistics are unaffected.");
		return;
	}

	unsigned char *pData = nullptr;
	size_t DataSize = 0;
	pRequest->Result(&pData, &DataSize);
	if(pData == nullptr || DataSize == 0)
	{
		SetStatus(EStatus::ERROR, "Official lookup failed: empty response. Local statistics are unaffected.");
		return;
	}

	json_value *pRoot = pRequest->ResultJson();
	if(pRoot == nullptr)
	{
		// ResultJson() may not expose the parsed value for all request types; parse the buffer directly as fallback.
		json_settings Settings{};
		char aError[256] = "";
		pRoot = JsonParseEx(&Settings, (const char *)pData, DataSize, aError);
	}
	if(pRoot == nullptr || pRoot->type != json_object)
	{
		if(pRoot != nullptr)
			json_value_free(pRoot);
		SetStatus(EStatus::ERROR, "Official lookup failed: invalid response. Local statistics are unaffected.");
		return;
	}

	const char *pPlayer = JsonStringField(pRoot, "player");
	if(pPlayer == nullptr || pPlayer[0] == '\0')
	{
		// The endpoint answers with an empty object when the player has no
		// official profile. That is not a result and must not be cached.
		json_value_free(pRoot);
		SetStatus(EStatus::ERROR, "No official DDNet profile found for this player. Local statistics are unaffected.");
		return;
	}
	const json_value *pRankObject = json_object_get(pRoot, "rank");
	const json_value *pPointsObject = json_object_get(pRoot, "points");
	const json_value *pLastFinishes = json_object_get(pRoot, "last_finishes");

	int Rank = JsonIntField(pRankObject, "rank");
	int Points = JsonIntField(pPointsObject, "points");
	if(Points == 0 && pRankObject != nullptr)
		Points = JsonIntField(pRankObject, "points");
	int LastFinishes = 0;
	if(pLastFinishes != nullptr && pLastFinishes->type == json_array)
		LastFinishes = json_array_length(pLastFinishes);

	SMapStatsOnlineCache Result;
	str_copy(Result.m_aPlayer, pPlayer, sizeof(Result.m_aPlayer));
	Result.m_Rank = Rank;
	Result.m_Points = Points;
	Result.m_LastFinishes = LastFinishes;
	Result.m_FetchedAt = (int64_t)time(nullptr);
	json_value_free(pRoot);

	m_Profile = Result;
	m_NewResult = true;
	SetStatus(EStatus::DONE, "Official DDNet profile loaded.");
}
