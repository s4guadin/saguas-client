#include "saguas_translate.h"

#include <base/log.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/http.h>
#include <engine/shared/config.h>
#include <engine/shared/json.h>
#include <engine/shared/jsonwriter.h>

#include <game/client/gameclient.h>
#include <game/localization.h>

#include <cctype>

namespace
{
	constexpr int MAX_JOBS = 16;
	constexpr int MAX_ACTIVE = 2;
	constexpr int MAX_CACHE = 512;
	constexpr int64_t GOOGLE_BLOCK_SECONDS = 10 * 60;

	const CSaguasTranslate::SLanguage s_aLanguages[] = {
		{"pt", "Português"},
		{"en", "English"},
		{"es", "Español"},
		{"fr", "Français"},
		{"de", "Deutsch"},
		{"it", "Italiano"},
		{"nl", "Nederlands"},
		{"sv", "Svenska"},
		{"da", "Dansk"},
		{"fi", "Suomi"},
		{"no", "Norsk"},
		{"pl", "Polski"},
		{"cs", "Čeština"},
		{"sk", "Slovenčina"},
		{"hu", "Magyar"},
		{"ro", "Română"},
		{"bg", "Български"},
		{"el", "Ελληνικά"},
		{"ru", "Русский"},
		{"uk", "Українська"},
		{"tr", "Türkçe"},
		{"ar", "العربية"},
		{"fa", "فارسی"},
		{"he", "עברית"},
		{"hi", "हिन्दी"},
		{"ja", "日本語"},
		{"ko", "한국어"},
		{"zh-CN", "中文 (简体)"},
		{"zh-TW", "中文 (繁體)"},
		{"id", "Bahasa Indonesia"},
		{"vi", "Tiếng Việt"},
		{"th", "ไทย"},
	};

	void UrlEncode(const char *pText, char *pOut, size_t Size)
	{
		size_t Pos = 0;
		for(const char *p = pText; *p && Pos + 4 < Size; ++p)
		{
			const unsigned char c = (unsigned char)*p;
			if(isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
				pOut[Pos++] = (char)c;
			else
			{
				str_format(pOut + Pos, 4, "%%%02X", c);
				Pos += 3;
			}
		}
		pOut[Pos] = '\0';
	}

	// "pt-BR", "PT" and "pt" are the same language here.
	bool SameLanguage(const char *pA, const char *pB)
	{
		if(pA[0] == '\0' || pB[0] == '\0')
			return false;
		return tolower((unsigned char)pA[0]) == tolower((unsigned char)pB[0]) && tolower((unsigned char)pA[1]) == tolower((unsigned char)pB[1]);
	}

	// Numbers, punctuation and emoticons only: nothing to translate.
	bool HasWords(const char *pText)
	{
		for(const char *p = pText; *p; ++p)
		{
			const unsigned char c = (unsigned char)*p;
			if(isalpha(c) || c >= 0x80)
				return true;
		}
		return false;
	}

	// Same words, ignoring case, spaces and punctuation: "123 :D" and "123:D".
	bool SameWords(const char *pA, const char *pB)
	{
		const auto Next = [](const char *&p) {
			while(*p && (unsigned char)*p < 0x80 && !isalnum((unsigned char)*p))
				++p;
			return *p ? tolower((unsigned char)*p++) : 0;
		};
		while(true)
		{
			const int A = Next(pA);
			if(A != Next(pB))
				return false;
			if(A == 0)
				return true;
		}
	}

	std::string CacheKey(const char *pTarget, const char *pText)
	{
		return std::string(pTarget) + '\x1f' + pText;
	}

	bool IsLocalServer()
	{
		return str_startswith(g_Config.m_SgAccountUrl, "http://127.0.0.1:") != nullptr;
	}

	bool FallbackConfigured()
	{
		return str_startswith(g_Config.m_SgAccountUrl, "https://") != nullptr || IsLocalServer();
	}
} // namespace

const CSaguasTranslate::SLanguage *CSaguasTranslate::Languages()
{
	return s_aLanguages;
}

int CSaguasTranslate::NumLanguages()
{
	return (int)std::size(s_aLanguages);
}

int CSaguasTranslate::FindLanguage(const char *pCode)
{
	for(int i = 0; i < NumLanguages(); i++)
		if(str_comp(s_aLanguages[i].m_pCode, pCode) == 0)
			return i;
	return -1;
}

void CSaguasTranslate::OnConsoleInit()
{
	Console()->Register("sg_translate_test", "r[text]", CFGFLAG_CLIENT, ConTranslateTest, this, "Show a chat line from a test player and translate it");
}

void CSaguasTranslate::ConTranslateTest(IConsole::IResult *pResult, void *pUserData)
{
	CSaguasTranslate *pThis = static_cast<CSaguasTranslate *>(pUserData);
	str_copy(pThis->m_aTestText, pResult->GetString(0));
}

bool CSaguasTranslate::UsingFallback() const
{
	return time_get() < m_GoogleBlockedUntil;
}

void CSaguasTranslate::OnReset()
{
	for(SJob &Job : m_vJobs)
		if(Job.m_pRequest)
			Job.m_pRequest->Abort();
	m_vJobs.clear();
}

void CSaguasTranslate::OnShutdown()
{
	OnReset();
}

void CSaguasTranslate::QueueLine(int LineId, int ClientId, const char *pText)
{
	if(LineId < 0 || pText == nullptr || pText[0] == '\0')
		return;

	// Your own messages come back from the server: show what you wrote.
	if(ClientId == GameClient()->m_aLocalIds[0] || (Client()->DummyConnected() && ClientId == GameClient()->m_aLocalIds[1]))
	{
		for(const auto &[Translated, Original] : m_vSent)
		{
			if(Translated == pText)
			{
				GameClient()->m_Chat.SetLineTranslation(LineId, pText, Original.c_str());
				break;
			}
		}
		return;
	}

	if(!g_Config.m_SgTranslate || !g_Config.m_SgTranslateIn || ClientId < 0 || !HasWords(pText))
		return;
	const char *pTarget = FindLanguage(g_Config.m_SgTranslateInTarget) >= 0 ? g_Config.m_SgTranslateInTarget : "pt";

	const auto It = m_Cache.find(CacheKey(pTarget, pText));
	if(It != m_Cache.end())
	{
		if(!It->second.empty())
			GameClient()->m_Chat.SetLineTranslation(LineId, pText, It->second.c_str());
		return;
	}
	if((int)m_vJobs.size() >= MAX_JOBS)
		return;

	SJob Job;
	Job.m_LineId = LineId;
	str_copy(Job.m_aText, pText);
	str_copy(Job.m_aTarget, pTarget);
	m_vJobs.push_back(std::move(Job));
}

bool CSaguasTranslate::QueueOutgoing(int Team, const char *pText)
{
	if(!g_Config.m_SgTranslate || !g_Config.m_SgTranslateOut || pText == nullptr || pText[0] == '/' || !HasWords(pText))
		return false;
	if((int)m_vJobs.size() >= MAX_JOBS)
		return false;
	const char *pTarget = FindLanguage(g_Config.m_SgTranslateOutTarget) >= 0 ? g_Config.m_SgTranslateOutTarget : "en";

	const auto It = m_Cache.find(CacheKey(pTarget, pText));
	if(It != m_Cache.end() && !It->second.empty())
	{
		GameClient()->m_Chat.SendTranslatedChatQueued(Team, It->second.c_str());
		m_vSent.emplace_back(It->second, pText);
		return true;
	}

	SJob Job;
	Job.m_Outgoing = true;
	Job.m_Team = Team;
	str_copy(Job.m_aText, pText);
	str_copy(Job.m_aTarget, pTarget);
	// Your messages go before the queued chat lines.
	m_vJobs.insert(m_vJobs.begin(), std::move(Job));
	return true;
}

void CSaguasTranslate::Start(SJob &Job)
{
	Job.m_Started = true;
	Job.m_Deadline = time_get() + time_freq() * 15;
	if(UsingFallback() && FallbackConfigured())
		Job.m_Service = EService::SAGUAS;

	if(Job.m_Service == EService::GOOGLE)
	{
		char aBody[MAX_CHAT_LENGTH * 3 + 128];
		str_format(aBody, sizeof(aBody), "client=gtx&sl=auto&dt=t&tl=%s&q=", Job.m_aTarget);
		UrlEncode(Job.m_aText, aBody + str_length(aBody), sizeof(aBody) - str_length(aBody));
		Job.m_pRequest = HttpGet("https://translate.googleapis.com/translate_a/single");
		Job.m_pRequest->HeaderString("Content-Type", "application/x-www-form-urlencoded");
		Job.m_pRequest->Post((const unsigned char *)aBody, str_length(aBody));
	}
	else
	{
		CJsonStringWriter Json;
		Json.BeginObject();
		Json.WriteAttribute("text");
		Json.WriteStrValue(Job.m_aText);
		Json.WriteAttribute("target");
		Json.WriteStrValue(Job.m_aTarget);
		Json.EndObject();
		char aUrl[256];
		str_format(aUrl, sizeof(aUrl), "%s/v1/translate", g_Config.m_SgAccountUrl);
		Job.m_pRequest = HttpPostJson(aUrl, Json.GetOutputString().c_str());
		Job.m_pRequest->AllowHttp(IsLocalServer());
	}
	Job.m_pRequest->Timeout(CTimeout{4000, 12000, 0, 0});
	Job.m_pRequest->MaxResponseSize(64 * 1024);
	Job.m_pRequest->WriteToMemory();
	Job.m_pRequest->FailOnErrorStatus(false);
	Job.m_pRequest->LogProgress(HTTPLOG::NONE);
	Http()->Run(Job.m_pRequest);
}

std::optional<bool> CSaguasTranslate::Poll(SJob &Job, SResult &Result, int *pStatus)
{
	*pStatus = 0;
	if(!Job.m_pRequest->Done())
		return std::nullopt;
	if(Job.m_pRequest->State() != EHttpState::DONE)
		return false;
	*pStatus = Job.m_pRequest->StatusCode();
	if(*pStatus != 200)
		return false;

	json_value *pRoot = Job.m_pRequest->ResultJson();
	if(pRoot == nullptr)
		return false;
	if(Job.m_Service == EService::GOOGLE)
	{
		// [[["translated","original",...],...],null,"detected language",...]
		const json_value *pSentences = pRoot->type == json_array ? json_array_get(pRoot, 0) : &json_value_none;
		if(pSentences->type == json_array)
		{
			for(int i = 0; i < json_array_length(pSentences); i++)
			{
				const json_value *pPart = json_array_get(json_array_get(pSentences, i), 0);
				if(pPart->type == json_string)
					str_append(Result.m_aText, json_string_get(pPart));
			}
		}
		const json_value *pLanguage = pRoot->type == json_array ? json_array_get(pRoot, 2) : &json_value_none;
		if(pLanguage->type == json_string)
			str_copy(Result.m_aLanguage, json_string_get(pLanguage));
	}
	else if(pRoot->type == json_object)
	{
		const json_value *pText = json_object_get(pRoot, "text");
		if(pText->type == json_string)
			str_copy(Result.m_aText, json_string_get(pText));
		const json_value *pLanguage = json_object_get(pRoot, "language");
		if(pLanguage->type == json_string)
			str_copy(Result.m_aLanguage, json_string_get(pLanguage));
	}
	json_value_free(pRoot);
	str_utf8_trim_right(Result.m_aText);
	return Result.m_aText[0] != '\0';
}

void CSaguasTranslate::Remember(const SJob &Job, const char *pTranslation)
{
	if((int)m_Cache.size() >= MAX_CACHE)
		m_Cache.clear();
	m_Cache[CacheKey(Job.m_aTarget, Job.m_aText)] = pTranslation;
}

void CSaguasTranslate::Finish(SJob &Job, bool Success, const SResult &Result)
{
	if(!Success)
	{
		if(Job.m_Outgoing)
		{
			// Better an untranslated message than a lost one.
			GameClient()->m_Chat.SendTranslatedChatQueued(Job.m_Team, Job.m_aText);
			GameClient()->m_Chat.Echo(Localize("Translation failed, the message was sent as you wrote it"));
		}
		else if(time_get() > m_LastFailureNotice + time_freq() * 60)
		{
			log_info("saguas/translate", "translation is unavailable right now");
			m_LastFailureNotice = time_get();
		}
		return;
	}

	const bool Same = SameLanguage(Result.m_aLanguage, Job.m_aTarget) || SameWords(Result.m_aText, Job.m_aText);
	if(Job.m_Outgoing)
	{
		const char *pSend = Same ? Job.m_aText : Result.m_aText;
		char aSend[MAX_CHAT_LENGTH];
		str_copy(aSend, pSend);
		GameClient()->m_Chat.SendTranslatedChatQueued(Job.m_Team, aSend);
		if(!Same)
		{
			if(m_vSent.size() >= 8)
				m_vSent.erase(m_vSent.begin());
			m_vSent.emplace_back(aSend, Job.m_aText);
		}
		Remember(Job, aSend);
		return;
	}

	// An empty cache entry means "already in your language".
	Remember(Job, Same ? "" : Result.m_aText);
	if(!Same)
		GameClient()->m_Chat.SetLineTranslation(Job.m_LineId, Job.m_aText, Result.m_aText);
}

void CSaguasTranslate::OnUpdate()
{
	if(m_aTestText[0] != '\0' && (Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK))
	{
		// A line that looks like a player message, without a real player.
		const int LineId = GameClient()->m_Chat.AddLine(-2, 0, m_aTestText);
		if(LineId >= 0 && g_Config.m_SgTranslate && g_Config.m_SgTranslateIn)
		{
			SJob Job;
			Job.m_LineId = LineId;
			str_copy(Job.m_aText, m_aTestText);
			str_copy(Job.m_aTarget, FindLanguage(g_Config.m_SgTranslateInTarget) >= 0 ? g_Config.m_SgTranslateInTarget : "pt");
			m_vJobs.push_back(std::move(Job));
		}
		m_aTestText[0] = '\0';
	}

	const int64_t Now = time_get();
	int Active = 0;
	for(size_t i = 0; i < m_vJobs.size();)
	{
		SJob &Job = m_vJobs[i];
		if(!Job.m_Started)
		{
			++i;
			continue;
		}
		SResult Result;
		int Status = 0;
		std::optional<bool> Done = Now > Job.m_Deadline ? std::optional<bool>(false) : Poll(Job, Result, &Status);
		if(!Done.has_value())
		{
			++Active;
			++i;
			continue;
		}
		Job.m_pRequest->Abort();
		Job.m_pRequest = nullptr;

		// Google blocks by IP with 429 or a captcha page: use the SAGUAS server for a while.
		if(!*Done && Job.m_Service == EService::GOOGLE && FallbackConfigured() && Status != 400)
		{
			if(!UsingFallback())
				log_info("saguas/translate", "Google translation failed (status %d), using the SAGUAS server", Status);
			m_GoogleBlockedUntil = Now + time_freq() * GOOGLE_BLOCK_SECONDS;
			Job.m_Service = EService::SAGUAS;
			Job.m_Started = false;
			++i;
			continue;
		}
		Finish(Job, *Done, Result);
		m_vJobs.erase(m_vJobs.begin() + i);
	}

	if(!g_Config.m_SgTranslate)
	{
		// Turned off: drop chat lines, but still send messages already written.
		for(size_t i = 0; i < m_vJobs.size();)
		{
			if(!m_vJobs[i].m_Started && !m_vJobs[i].m_Outgoing)
				m_vJobs.erase(m_vJobs.begin() + i);
			else
				++i;
		}
	}

	for(SJob &Job : m_vJobs)
	{
		if(Active >= MAX_ACTIVE || Now < m_NextRequestTime)
			break;
		if(Job.m_Started)
			continue;
		Start(Job);
		++Active;
		m_NextRequestTime = Now + time_freq() / 2;
	}
}
