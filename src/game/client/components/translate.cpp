/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "translate.h"

#include <base/log.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/shared/json.h>
#include <engine/shared/jsonwriter.h>

#include <game/client/gameclient.h>
#include <game/client/render.h>
#include <game/client/ui.h>
#include <game/localization.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

static int s_OpenPopup = -1;
static int s_PopupScroll = 0;

static const float s_WindowWidth = 260.0f;
static const float s_WindowHeight = 154.0f;
static const float s_TitleHeight = 22.0f;
static const float s_ButtonWidth = 118.0f;

static const CTranslate::SLanguage s_aLanguages[] = {
	{"auto", "Detect language"},
	{"en", "English"},
	{"pt", "Português"},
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

static const char *const s_apBackendValues[] = {"google", "deepl", "libretranslate"};
static const char *const s_apBackendNames[] = {"Google", "DeepL", "LibreTranslate"};
static const int s_NumBackends = 3;

const CTranslate::SLanguage *CTranslate::Languages()
{
	return s_aLanguages;
}

int CTranslate::NumLanguages()
{
	return (int)(sizeof(s_aLanguages) / sizeof(s_aLanguages[0]));
}

int CTranslate::FindLanguage(const char *pCode)
{
	if(pCode == nullptr)
		return -1;
	for(int i = 0; i < NumLanguages(); i++)
	{
		if(str_comp(s_aLanguages[i].m_pCode, pCode) == 0)
			return i;
	}
	return -1;
}

namespace {

bool IsAutoLanguage(const char *pLanguage)
{
	return pLanguage == nullptr || pLanguage[0] == '\0' || str_comp_nocase(pLanguage, "auto") == 0;
}

bool LanguagesEqual(const char *pA, const char *pB)
{
	if(IsAutoLanguage(pA) || IsAutoLanguage(pB))
		return false;
	return str_comp_nocase(pA, pB) == 0;
}

void UrlEncode(const char *pText, char *pOut, size_t Length)
{
	if(pText == nullptr || Length == 0)
		return;

	size_t OutPos = 0;
	for(const char *p = pText; *p && OutPos + 1 < Length; ++p)
	{
		const unsigned char c = (unsigned char)*p;
		if(isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
		{
			pOut[OutPos++] = (char)c;
		}
		else
		{
			if(OutPos + 3 >= Length)
				break;
			snprintf(pOut + OutPos, 4, "%%%02X", c);
			OutPos += 3;
		}
	}
	pOut[OutPos] = '\0';
}

void NormalizeLanguageCode(const char *pLanguage, char *pOut, size_t Size)
{
	if(pOut == nullptr || Size == 0)
		return;
	pOut[0] = '\0';
	if(pLanguage == nullptr || pLanguage[0] == '\0')
		return;

	char aLower[32] = "";
	int Length = 0;
	for(const char *p = pLanguage; *p && Length < (int)sizeof(aLower) - 1; ++p)
	{
		const unsigned char c = (unsigned char)*p;
		if(c == '-' || c == '_' || c == ';' || c == ',' || c == '|' || isspace(c))
			break;
		if(isalnum(c))
			aLower[Length++] = (char)tolower(c);
	}
	aLower[Length] = '\0';

	struct SMapping
	{
		const char *m_pFrom;
		const char *m_pTo;
	};
	static const SMapping s_aMappings[] = {
		{"auto", "auto"},
		{"ru", "ru"}, {"russian", "ru"},
		{"en", "en"}, {"english", "en"},
		{"de", "de"}, {"german", "de"},
		{"fr", "fr"}, {"french", "fr"},
		{"es", "es"}, {"spanish", "es"},
		{"pl", "pl"}, {"polish", "pl"},
		{"zh", "zh"}, {"cn", "zh"}, {"chinese", "zh"},
		{"pt", "pt"}, {"portuguese", "pt"}, {"brazilian", "pt"},
		{"tr", "tr"}, {"turkish", "tr"},
	};
	for(const SMapping &Mapping : s_aMappings)
	{
		if(str_comp(aLower, Mapping.m_pFrom) == 0)
		{
			str_copy(pOut, Mapping.m_pTo, Size);
			return;
		}
	}
}

void NormalizeTranslatedText(char *pText, size_t Size)
{
	if(pText == nullptr || pText[0] == '\0')
		return;

	std::string Decoded;
	bool HasEscape = false;
	for(size_t i = 0; pText[i]; ++i)
	{
		if(pText[i] == '%' && pText[i + 1] && pText[i + 2] && isxdigit((unsigned char)pText[i + 1]) && isxdigit((unsigned char)pText[i + 2]))
		{
			const char aHex[] = {pText[i + 1], pText[i + 2], '\0'};
			Decoded.push_back((char)strtol(aHex, nullptr, 16));
			HasEscape = true;
			i += 2;
		}
		else if(pText[i] == '+')
			Decoded.push_back(' ');
		else
			Decoded.push_back(pText[i]);
	}
	if(HasEscape)
		str_copy(pText, Decoded.c_str(), Size);
}

bool IsPunctuationCodepoint(int Code)
{
	if(Code < 0x80)
		return Code > 0 && std::strchr("!\"#%&'()*,-./:;?@[\\]_{}", Code) != nullptr;
	static constexpr int s_aaRanges[][2] = {
		{0x00A1, 0x00A1}, {0x00A7, 0x00A7}, {0x00AB, 0x00AB}, {0x00B6, 0x00B7},
		{0x00BB, 0x00BB}, {0x00BF, 0x00BF}, {0x02BC, 0x02BC}, {0x037E, 0x037E},
		{0x0387, 0x0387}, {0x055A, 0x055F}, {0x0589, 0x058A}, {0x05BE, 0x05BE},
		{0x05C0, 0x05C0}, {0x05C3, 0x05C3}, {0x05C6, 0x05C6}, {0x05F3, 0x05F4},
		{0x0609, 0x060A}, {0x060C, 0x060D}, {0x061B, 0x061B}, {0x061D, 0x061F},
		{0x066A, 0x066D}, {0x06D4, 0x06D4}, {0x0700, 0x070D}, {0x0964, 0x0965},
		{0x0970, 0x0970}, {0x0E4F, 0x0E4F}, {0x0E5A, 0x0E5B}, {0x2010, 0x2027},
		{0x2030, 0x2043}, {0x2045, 0x2051}, {0x2053, 0x205E}, {0x2E00, 0x2E2E},
		{0x2E30, 0x2E4F}, {0x2E52, 0x2E5D}, {0x3001, 0x3003}, {0x3008, 0x3011},
		{0x3014, 0x301F}, {0x3030, 0x3030}, {0x303D, 0x303D}, {0x30A0, 0x30A0},
		{0x30FB, 0x30FB}, {0xFE10, 0xFE19}, {0xFE30, 0xFE52}, {0xFE54, 0xFE61},
		{0xFE63, 0xFE63}, {0xFE68, 0xFE68}, {0xFE6A, 0xFE6B}, {0xFF01, 0xFF03},
		{0xFF05, 0xFF0A}, {0xFF0C, 0xFF0F}, {0xFF1A, 0xFF1B}, {0xFF1F, 0xFF20},
		{0xFF3B, 0xFF3D}, {0xFF3F, 0xFF3F}, {0xFF5B, 0xFF5B}, {0xFF5D, 0xFF5D},
		{0xFF5F, 0xFF65},
	};
	for(const auto &aRange : s_aaRanges)
	{
		if(Code < aRange[0])
			break;
		if(Code <= aRange[1])
			return true;
	}
	return false;
}

void StripPunctuationFromTranslatedText(char *pText)
{
	char *pWrite = pText;
	const char *pRead = pText;
	while(*pRead)
	{
		const char *pBefore = pRead;
		const int Code = str_utf8_decode(&pRead);
		if(Code < 0)
			break;
		if(IsPunctuationCodepoint(Code))
		{
			constexpr int TEXT_PRESENTATION_SELECTOR = 0xFE0E;
			constexpr int EMOJI_PRESENTATION_SELECTOR = 0xFE0F;
			constexpr int COMBINING_KEYCAP = 0x20E3;
			const char *pNext = pRead;
			const int Next = *pNext ? str_utf8_decode(&pNext) : 0;
			const char *pKeycap = pNext;
			const bool IsKeycap = (Code == '#' || Code == '*') &&
					      (Next == COMBINING_KEYCAP || (Next == EMOJI_PRESENTATION_SELECTOR && *pKeycap && str_utf8_decode(&pKeycap) == COMBINING_KEYCAP));
			const bool IsEmojiVariant = Next == EMOJI_PRESENTATION_SELECTOR &&
						    (Code == 0x203C || Code == 0x2049 || Code == 0x3030 || Code == 0x303D);
			if(!IsKeycap && !IsEmojiVariant)
			{
				if(Next == TEXT_PRESENTATION_SELECTOR || Next == EMOJI_PRESENTATION_SELECTOR)
					pRead = pNext;
				continue;
			}
		}
		while(pBefore < pRead)
			*pWrite++ = *pBefore++;
	}
	*pWrite = '\0';
}

void MakeCacheKey(char *pBuf, size_t BufSize, const char *pSource, const char *pTarget, const char *pText)
{
	str_format(pBuf, (int)BufSize, "%s\x1f%s\x1f%s", pSource, pTarget, pText);
}

void NormalizeEndpointUrl(const char *pUrl, char *pOut, size_t OutSize)
{
	if(pUrl == nullptr || pUrl[0] == '\0')
	{
		str_copy(pOut, "", OutSize);
		return;
	}
	while(*pUrl && isspace((unsigned char)*pUrl))
		++pUrl;
	if(str_startswith(pUrl, "http://") || str_startswith(pUrl, "https://"))
		str_copy(pOut, pUrl, OutSize);
	else
		str_format(pOut, OutSize, "http://%s", pUrl);
}

} // namespace

class CTranslateBackendHttp : public ITranslateBackend
{
protected:
	std::shared_ptr<IHttpRequest> m_pRequest;

	virtual bool ParseResponse(STranslateResult &Out) = 0;

	void Start(IHttp *pHttp, std::unique_ptr<IHttpRequest> pRequest)
	{
		m_pRequest = std::shared_ptr<IHttpRequest>(std::move(pRequest));
		pHttp->Run(m_pRequest);
	}

public:
	std::optional<bool> Update(STranslateResult &Out) override
	{
		if(!m_pRequest)
		{
			str_copy(Out.m_aText, "Request not started");
			Out.m_Error = true;
			return false;
		}
		if(!m_pRequest->Done())
			return std::nullopt;
		if(m_pRequest->State() != EHttpState::DONE)
		{
			str_copy(Out.m_aText, "Network error");
			Out.m_Error = true;
			return false;
		}
		const int Status = m_pRequest->StatusCode();
		if(Status != 200)
		{
			str_format(Out.m_aText, sizeof(Out.m_aText), "HTTP %d", Status);
			Out.m_Error = true;
			return false;
		}
		const bool Success = ParseResponse(Out);
		Out.m_Error = !Success;
		return Success;
	}

	void Abort() override
	{
		if(m_pRequest)
			m_pRequest->Abort();
	}
};

class CTranslateBackendGoogle : public CTranslateBackendHttp
{
	bool ParseResponse(STranslateResult &Out) override
	{
		json_value *pRoot = m_pRequest->ResultJson();
		if(pRoot == nullptr || pRoot->type != json_array || json_array_length(pRoot) < 3)
		{
			str_copy(Out.m_aText, "Unexpected response format");
			json_value_free(pRoot);
			return false;
		}

		char aText[sizeof(Out.m_aText)] = "";
		const json_value *pSentences = json_array_get(pRoot, 0);
		if(pSentences != &json_value_none && pSentences->type == json_array)
		{
			for(int i = 0; i < json_array_length(pSentences); ++i)
			{
				const json_value *pSentence = json_array_get(pSentences, i);
				if(pSentence == &json_value_none || pSentence->type != json_array)
					continue;
				const json_value *pTranslated = json_array_get(pSentence, 0);
				if(pTranslated != &json_value_none && pTranslated->type == json_string)
					str_append(aText, json_string_get(pTranslated));
			}
		}

		const json_value *pLanguage = json_array_get(pRoot, 2);
		if(pLanguage != &json_value_none && pLanguage->type == json_string)
			str_copy(Out.m_aLanguage, json_string_get(pLanguage));
		json_value_free(pRoot);

		if(aText[0] == '\0')
		{
			str_copy(Out.m_aText, "Empty translation");
			return false;
		}
		str_copy(Out.m_aText, aText);
		NormalizeTranslatedText(Out.m_aText, sizeof(Out.m_aText));
		return true;
	}

public:
	CTranslateBackendGoogle(IHttp *pHttp, const char *pText, const char *pSource, const char *pTarget)
	{
		char aBody[4096];
		str_format(aBody, sizeof(aBody), "client=gtx&sl=%s&dt=t&tl=%s&q=",
			IsAutoLanguage(pSource) ? "auto" : pSource, pTarget);
		UrlEncode(pText, aBody + str_length(aBody), sizeof(aBody) - str_length(aBody));

		std::unique_ptr<IHttpRequest> pRequest = HttpGet("https://translate.googleapis.com/translate_a/single");
		pRequest->HeaderString("Content-Type", "application/x-www-form-urlencoded");
		pRequest->Timeout(CTimeout{4000, 12000, 0, 0});
		pRequest->MaxResponseSize(64 * 1024);
		pRequest->FailOnErrorStatus(false);
		pRequest->Post((const unsigned char *)aBody, str_length(aBody));
		Start(pHttp, std::move(pRequest));
	}
};

class CTranslateBackendDeepL : public CTranslateBackendHttp
{
	static void EncodeDeepLLanguage(const char *pLanguage, char *pOut, size_t Size, bool Target)
	{
		if(pOut == nullptr || Size == 0)
			return;
		pOut[0] = '\0';
		char aNorm[16] = "";
		NormalizeLanguageCode(pLanguage, aNorm, sizeof(aNorm));
		if(aNorm[0] == '\0' || str_comp(aNorm, "auto") == 0)
			return;
		if(str_comp(aNorm, "en") == 0)
		{
			str_copy(pOut, Target ? "EN-US" : "EN", Size);
			return;
		}
		if(str_comp(aNorm, "pt") == 0)
		{
			str_copy(pOut, "PT-BR", Size);
			return;
		}
		if(str_comp(aNorm, "uk") == 0)
		{
			str_copy(pOut, "UK", Size);
			return;
		}
		if(str_comp(aNorm, "no") == 0 || str_comp(aNorm, "nb") == 0)
		{
			str_copy(pOut, "NB", Size);
			return;
		}
		if(str_length(aNorm) >= 2)
		{
			pOut[0] = (char)toupper((unsigned char)aNorm[0]);
			pOut[1] = (char)toupper((unsigned char)aNorm[1]);
			pOut[2] = '\0';
		}
	}

	bool ParseResponse(STranslateResult &Out) override
	{
		json_value *pRoot = m_pRequest->ResultJson();
		if(pRoot == nullptr || pRoot->type != json_object)
		{
			str_copy(Out.m_aText, "Unexpected response format");
			json_value_free(pRoot);
			return false;
		}

		const json_value *pMessage = json_object_get(pRoot, "message");
		if(pMessage != &json_value_none && pMessage->type == json_string)
		{
			str_copy(Out.m_aText, json_string_get(pMessage));
			json_value_free(pRoot);
			return false;
		}

		const json_value *pTranslations = json_object_get(pRoot, "translations");
		if(pTranslations == &json_value_none || pTranslations->type != json_array || json_array_length(pTranslations) < 1)
		{
			str_copy(Out.m_aText, "No translations");
			json_value_free(pRoot);
			return false;
		}

		const json_value *pEntry = json_array_get(pTranslations, 0);
		if(pEntry == &json_value_none || pEntry->type != json_object)
		{
			str_copy(Out.m_aText, "Invalid translation entry");
			json_value_free(pRoot);
			return false;
		}

		const json_value *pText = json_object_get(pEntry, "text");
		if(pText == &json_value_none || pText->type != json_string)
		{
			str_copy(Out.m_aText, "No translation text");
			json_value_free(pRoot);
			return false;
		}
		str_copy(Out.m_aText, json_string_get(pText));
		const json_value *pDetected = json_object_get(pEntry, "detected_source_language");
		if(pDetected != &json_value_none && pDetected->type == json_string)
			str_copy(Out.m_aLanguage, json_string_get(pDetected));
		json_value_free(pRoot);

		NormalizeTranslatedText(Out.m_aText, sizeof(Out.m_aText));
		return Out.m_aText[0] != '\0';
	}

public:
	CTranslateBackendDeepL(IHttp *pHttp, const char *pText, const char *pSource, const char *pTarget)
	{
		char aTarget[16] = "";
		char aSource[16] = "";
		EncodeDeepLLanguage(pTarget, aTarget, sizeof(aTarget), true);
		EncodeDeepLLanguage(pSource, aSource, sizeof(aSource), false);
		if(aTarget[0] == '\0')
			str_copy(aTarget, "EN-US", sizeof(aTarget));

		CJsonStringWriter Json;
		Json.BeginObject();
		Json.WriteAttribute("text");
		Json.BeginArray();
		Json.WriteStrValue(pText);
		Json.EndArray();
		if(aSource[0] != '\0')
		{
			Json.WriteAttribute("source_lang");
			Json.WriteStrValue(aSource);
		}
		Json.WriteAttribute("target_lang");
		Json.WriteStrValue(aTarget);
		Json.EndObject();
		std::string Body = Json.GetOutputString();

		char aEndpoint[256] = "";
		NormalizeEndpointUrl(g_Config.m_ClTranslateEndpoint[0] ? g_Config.m_ClTranslateEndpoint : "https://api-free.deepl.com/v2/translate", aEndpoint, sizeof(aEndpoint));

		std::unique_ptr<IHttpRequest> pRequest = HttpGet(aEndpoint);
		pRequest->Timeout(CTimeout{4000, 12000, 0, 0});
		pRequest->MaxResponseSize(64 * 1024);
		pRequest->FailOnErrorStatus(false);
		char aAuth[320];
		str_format(aAuth, sizeof(aAuth), "DeepL-Auth-Key %s", g_Config.m_ClTranslateKey);
		pRequest->HeaderString("Authorization", aAuth);
		pRequest->PostJson(Body.c_str());
		Start(pHttp, std::move(pRequest));
	}
};

class CTranslateBackendLibreTranslate : public CTranslateBackendHttp
{
	bool ParseResponse(STranslateResult &Out) override
	{
		json_value *pRoot = m_pRequest->ResultJson();
		if(pRoot == nullptr || pRoot->type != json_object)
		{
			str_copy(Out.m_aText, "Unexpected response format");
			json_value_free(pRoot);
			return false;
		}

		const json_value *pError = json_object_get(pRoot, "error");
		if(pError != &json_value_none)
		{
			if(pError->type == json_string)
				str_copy(Out.m_aText, json_string_get(pError));
			else
				str_copy(Out.m_aText, "LibreTranslate error");
			json_value_free(pRoot);
			return false;
		}

		const json_value *pTranslated = json_object_get(pRoot, "translatedText");
		if(pTranslated == &json_value_none || pTranslated->type != json_string)
		{
			str_copy(Out.m_aText, "No translatedText");
			json_value_free(pRoot);
			return false;
		}
		str_copy(Out.m_aText, json_string_get(pTranslated));

		const json_value *pDetected = json_object_get(pRoot, "detectedLanguage");
		if(pDetected != &json_value_none && pDetected->type == json_object)
		{
			const json_value *pLanguage = json_object_get(pDetected, "language");
			if(pLanguage != &json_value_none && pLanguage->type == json_string)
				str_copy(Out.m_aLanguage, json_string_get(pLanguage));
		}
		json_value_free(pRoot);

		NormalizeTranslatedText(Out.m_aText, sizeof(Out.m_aText));
		return Out.m_aText[0] != '\0';
	}

public:
	CTranslateBackendLibreTranslate(IHttp *pHttp, const char *pText, const char *pSource, const char *pTarget)
	{
		CJsonStringWriter Json;
		Json.BeginObject();
		Json.WriteAttribute("q");
		Json.WriteStrValue(pText);
		Json.WriteAttribute("source");
		Json.WriteStrValue(IsAutoLanguage(pSource) ? "auto" : pSource);
		Json.WriteAttribute("target");
		Json.WriteStrValue(pTarget);
		Json.WriteAttribute("format");
		Json.WriteStrValue("text");
		if(g_Config.m_ClTranslateKey[0] != '\0')
		{
			Json.WriteAttribute("api_key");
			Json.WriteStrValue(g_Config.m_ClTranslateKey);
		}
		Json.EndObject();
		std::string Body = Json.GetOutputString();

		char aEndpoint[256] = "";
		NormalizeEndpointUrl(g_Config.m_ClTranslateEndpoint[0] ? g_Config.m_ClTranslateEndpoint : "http://localhost:5000/translate", aEndpoint, sizeof(aEndpoint));

		std::unique_ptr<IHttpRequest> pRequest = HttpGet(aEndpoint);
		pRequest->AllowHttp(true);
		pRequest->Timeout(CTimeout{4000, 12000, 0, 0});
		pRequest->MaxResponseSize(64 * 1024);
		pRequest->FailOnErrorStatus(false);
		pRequest->PostJson(Body.c_str());
		Start(pHttp, std::move(pRequest));
	}
};

std::unique_ptr<ITranslateBackend> CTranslate::CreateBackend(const char *pText, const char *pSource, const char *pTarget)
{
	if(IsAutoLanguage(pTarget))
		return nullptr;

	const char *pBackend = g_Config.m_ClTranslateBackend;
	if(str_comp_nocase(pBackend, "google") == 0)
		return std::make_unique<CTranslateBackendGoogle>(Http(), pText, pSource, pTarget);
	if(str_comp_nocase(pBackend, "deepl") == 0)
	{
		if(g_Config.m_ClTranslateKey[0] == '\0')
			return nullptr;
		return std::make_unique<CTranslateBackendDeepL>(Http(), pText, pSource, pTarget);
	}
	if(str_comp_nocase(pBackend, "libretranslate") == 0)
		return std::make_unique<CTranslateBackendLibreTranslate>(Http(), pText, pSource, pTarget);
	return nullptr;
}

bool CTranslate::BackendReady() const
{
	const char *pBackend = g_Config.m_ClTranslateBackend;
	if(str_comp_nocase(pBackend, "deepl") == 0)
		return g_Config.m_ClTranslateKey[0] != '\0';
	return str_comp_nocase(pBackend, "google") == 0 || str_comp_nocase(pBackend, "libretranslate") == 0;
}

bool CTranslate::IsIgnoredLanguage(const char *pLanguage) const
{
	char aLanguage[16] = "";
	NormalizeLanguageCode(pLanguage, aLanguage, sizeof(aLanguage));
	if(aLanguage[0] == '\0' || str_comp(aLanguage, "auto") == 0)
		return false;

	const char *pToken = g_Config.m_ClTranslateIgnore;
	while(*pToken)
	{
		while(*pToken && (*pToken == ';' || *pToken == ',' || *pToken == '|' || isspace((unsigned char)*pToken)))
			++pToken;
		const char *pEnd = pToken;
		while(*pEnd && *pEnd != ';' && *pEnd != ',' && *pEnd != '|' && !isspace((unsigned char)*pEnd))
			++pEnd;
		char aToken[32] = "";
		str_copy(aToken, std::string(pToken, pEnd - pToken).c_str(), sizeof(aToken));
		char aNormalized[16] = "";
		NormalizeLanguageCode(aToken, aNormalized, sizeof(aNormalized));
		if(aNormalized[0] != '\0' && str_comp(aLanguage, aNormalized) == 0)
			return true;
		pToken = pEnd;
	}
	return false;
}

void CTranslate::OnConsoleInit()
{
	Console()->Register("translate_test", "s[text]", CFGFLAG_CLIENT, ConTranslateTest, this, "Translate a test message into the chat");
	Console()->Register("translate_test_out", "s[text]", CFGFLAG_CLIENT, ConTranslateTestOut, this, "Translate and send a test message");
}

void CTranslate::ConTranslateTest(IConsole::IResult *pResult, void *pUserData)
{
	CTranslate *pThis = static_cast<CTranslate *>(pUserData);
	str_copy(pThis->m_aTestText, pResult->GetString(0));
	pThis->m_TestPending = true;
	log_info("translate", "Test message queued for translation: %s", pThis->m_aTestText);
}

void CTranslate::ConTranslateTestOut(IConsole::IResult *pResult, void *pUserData)
{
	CTranslate *pThis = static_cast<CTranslate *>(pUserData);
	str_copy(pThis->m_aOutTestText, pResult->GetString(0));
	pThis->m_OutTestPending = true;
	log_info("translate", "Test outgoing message queued for translation: %s", pThis->m_aOutTestText);
}

void CTranslate::OnReset()
{
	for(SJob &Job : m_vJobs)
	{
		if(Job.m_pBackend)
			Job.m_pBackend->Abort();
	}
	m_vJobs.clear();
	m_NextRequestTime = 0;
}

void CTranslate::OnShutdown()
{
	OnReset();
}

void CTranslate::QueueLine(int LineId, const char *pText, bool Test)
{
	if(!g_Config.m_ClTranslate || !g_Config.m_ClTranslateIncoming || LineId < 0 || pText == nullptr || pText[0] == '\0')
		return;
	if(pText[0] == '/')
		return;

	const char *pSource = g_Config.m_ClTranslateSource;
	const char *pTarget = g_Config.m_ClTranslateTarget;
	if(FindLanguage(pSource) < 0)
		pSource = "auto";
	if(FindLanguage(pTarget) <= 0)
		pTarget = "pt";
	if(LanguagesEqual(pSource, pTarget))
		return;

	char aKey[MAX_CHAT_LENGTH + 64];
	MakeCacheKey(aKey, sizeof(aKey), pSource, pTarget, pText);
	const auto It = m_Cache.find(aKey);
	if(It != m_Cache.end())
	{
		if(str_comp(It->second.c_str(), pText) != 0)
			GameClient()->m_Chat.SetLineTranslated(LineId, pText, It->second.c_str());
		return;
	}

	if(m_vJobs.size() >= 16)
		return;

	SJob Job;
	Job.m_Type = SJob::EType::INCOMING;
	Job.m_LineId = LineId;
	Job.m_Test = Test;
	str_copy(Job.m_aOriginal, pText);
	str_copy(Job.m_aTextToTranslate, pText);
	str_copy(Job.m_aSource, pSource);
	str_copy(Job.m_aTarget, pTarget);
	m_vJobs.emplace_back(std::move(Job));
}

bool CTranslate::QueueOutgoing(int Team, const char *pText)
{
	if(!g_Config.m_ClTranslate || !g_Config.m_ClTranslateOutgoing || pText == nullptr || pText[0] == '\0')
		return false;
	if(pText[0] == '/')
		return false;

	const char *pSource = g_Config.m_ClTranslateOutSource;
	const char *pTarget = g_Config.m_ClTranslateOutTarget;
	if(FindLanguage(pSource) < 0)
		pSource = "auto";
	if(FindLanguage(pTarget) <= 0)
		pTarget = "en";
	if(LanguagesEqual(pSource, pTarget))
		return false;

	if(!BackendReady())
	{
		GameClient()->m_Chat.Echo(Localize("Translation service is not configured"));
		return true;
	}

	char aKey[MAX_CHAT_LENGTH + 64];
	MakeCacheKey(aKey, sizeof(aKey), pSource, pTarget, pText);
	const auto It = m_Cache.find(aKey);
	if(It != m_Cache.end())
	{
		GameClient()->m_Chat.SendTranslatedChatQueued(Team, It->second.c_str());
		return true;
	}

	if(m_vJobs.size() >= 16)
	{
		GameClient()->m_Chat.Echo(Localize("Translation queue is full; message was not sent"));
		return true;
	}

	SJob Job;
	Job.m_Type = SJob::EType::OUTGOING;
	Job.m_Team = Team;
	str_copy(Job.m_aOriginal, pText);
	str_copy(Job.m_aTextToTranslate, pText);
	str_copy(Job.m_aSource, pSource);
	str_copy(Job.m_aTarget, pTarget);
	m_vJobs.emplace_back(std::move(Job));
	return true;
}

void CTranslate::StartPendingJobs()
{
	if(time() < m_NextRequestTime)
		return;

	int Active = 0;
	for(const SJob &Job : m_vJobs)
		Active += Job.m_Started ? 1 : 0;

	while(Active < 2 && time() >= m_NextRequestTime)
	{
		SJob *pJob = nullptr;
		for(SJob &Job : m_vJobs)
		{
			if(!Job.m_Started)
			{
				pJob = &Job;
				break;
			}
		}
		if(pJob == nullptr)
			break;

		auto pBackend = CreateBackend(pJob->m_aTextToTranslate, pJob->m_aSource, pJob->m_aTarget);
		if(!pBackend)
		{
			if(pJob->m_Type == SJob::EType::OUTGOING)
				GameClient()->m_Chat.Echo(Localize("Translation service is not configured"));
			pJob->m_Started = true;
			pJob->m_Result.m_Error = true;
			str_copy(pJob->m_Result.m_aText, "Service not configured");
			str_copy(pJob->m_aOriginal, "");
			// Mark for removal by PollJobs using a finished deadline.
			pJob->m_Deadline = time() - 1;
			pJob->m_pBackend = nullptr;
			break;
		}

		pJob->m_pBackend = std::move(pBackend);
		pJob->m_Started = true;
		pJob->m_Deadline = time() + time_freq() * 20;
		m_NextRequestTime = time() + time_freq();
		Active++;
	}
}

void CTranslate::PollJobs()
{
	const int64_t Now = time();
	for(size_t i = 0; i < m_vJobs.size();)
	{
		SJob &Job = m_vJobs[i];
		if(!Job.m_Started)
		{
			++i;
			continue;
		}

		bool Remove = false;
		if(Job.m_pBackend == nullptr)
		{
			Remove = true;
		}
		else if(Now >= Job.m_Deadline)
		{
			str_copy(Job.m_Result.m_aText, Localize("Translation timed out"));
			Job.m_Result.m_Error = true;
			FinishJob(Job, false);
			Remove = true;
		}
		else
		{
			const std::optional<bool> Done = Job.m_pBackend->Update(Job.m_Result);
			if(Done.has_value())
			{
				FinishJob(Job, *Done);
				Remove = true;
			}
		}

		if(Remove)
			m_vJobs.erase(m_vJobs.begin() + i);
		else
			++i;
	}
}

void CTranslate::ApplyIncoming(const SJob &Job, const STranslateResult &Result)
{
	if(Job.m_Test)
		log_info("translate", "Test translation: '%s' -> '%s'", Job.m_aOriginal, Result.m_aText);
	log_debug("translate", "Translated chat message: '%s' -> '%s'", Job.m_aOriginal, Result.m_aText);

	const char *pDetected = Result.m_aLanguage;
	if(pDetected[0] != '\0' && IsIgnoredLanguage(pDetected))
		return;
	if(str_comp(Result.m_aText, Job.m_aOriginal) == 0)
		return;

	GameClient()->m_Chat.SetLineTranslated(Job.m_LineId, Job.m_aOriginal, Result.m_aText);

	char aKey[MAX_CHAT_LENGTH + 64];
	MakeCacheKey(aKey, sizeof(aKey), Job.m_aSource, Job.m_aTarget, Job.m_aOriginal);
	if(m_Cache.size() >= 512)
		m_Cache.clear();
	m_Cache[aKey] = Result.m_aText;
}

void CTranslate::ApplyOutgoing(const SJob &Job, const STranslateResult &Result)
{
	char aText[MAX_CHAT_LENGTH] = "";
	str_copy(aText, Result.m_aText);
	if(g_Config.m_ClTranslateStripPunctuation)
		StripPunctuationFromTranslatedText(aText);
	if(aText[0] == '\0')
	{
		GameClient()->m_Chat.Echo(Localize("Translation failed; message was not sent"));
		return;
	}

	GameClient()->m_Chat.SendTranslatedChatQueued(Job.m_Team, aText);
	log_info("translate", "Sent translated message: '%s' -> '%s'", Job.m_aOriginal, aText);

	char aKey[MAX_CHAT_LENGTH + 64];
	MakeCacheKey(aKey, sizeof(aKey), Job.m_aSource, Job.m_aTarget, Job.m_aOriginal);
	if(m_Cache.size() >= 512)
		m_Cache.clear();
	m_Cache[aKey] = aText;
}

void CTranslate::FinishJob(SJob &Job, bool Success)
{
	if(Job.m_pBackend)
		Job.m_pBackend->Abort();

	if(!Success || Job.m_Result.m_aText[0] == '\0')
	{
		if(Job.m_Type == SJob::EType::OUTGOING)
		{
			char aBuf[512];
			if(Job.m_Result.m_aText[0] != '\0')
				str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Translation failed; message was not sent"), Job.m_Result.m_aText);
			else
				str_copy(aBuf, Localize("Translation failed; message was not sent"));
			GameClient()->m_Chat.Echo(aBuf);
		}
		else
		{
			log_debug("translate", "Translation failed for '%s': %s", Job.m_aOriginal, Job.m_Result.m_aText);
		}
		return;
	}

	if(Job.m_Type == SJob::EType::INCOMING)
		ApplyIncoming(Job, Job.m_Result);
	else
		ApplyOutgoing(Job, Job.m_Result);
}

void CTranslate::OnUpdate()
{
	if(m_TestPending && (Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK))
	{
		m_TestPending = false;
		const int LineId = GameClient()->m_Chat.AddLine(-2, 0, m_aTestText);
		QueueLine(LineId, GameClient()->m_Chat.GetLineText(LineId), true);
	}

	if(m_OutTestPending && Client()->State() == IClient::STATE_ONLINE)
	{
		m_OutTestPending = false;
		if(!QueueOutgoing(0, m_aOutTestText))
			log_info("translate", "Outgoing test not queued (outgoing translation disabled)");
	}

	if(!g_Config.m_ClTranslate)
	{
		OnReset();
		return;
	}

	StartPendingJobs();
	PollJobs();
}

bool CTranslate::OnCursorMove(float x, float y, IInput::ECursorType CursorType)
{
	if(!GameClient()->m_Chat.IsActive())
		return false;

	const float ScaleX = Ui()->Screen()->w / (float)Graphics()->WindowWidth();
	const float ScaleY = Ui()->Screen()->h / (float)Graphics()->WindowHeight();
	m_CursorPos += vec2(x * ScaleX, y * ScaleY);
	return true;
}

void CTranslate::OnRender()
{
	if(!GameClient()->m_Chat.IsActive())
	{
		s_OpenPopup = -1;
		m_WasChatActive = false;
		m_Dragging = false;
		m_MouseDown = false;
		return;
	}

	const CUIRect *pScreen = Ui()->Screen();

	vec2 Pos;
	if(g_Config.m_ClTranslateWinX >= 0 && g_Config.m_ClTranslateWinY >= 0)
		Pos = vec2((float)g_Config.m_ClTranslateWinX, (float)g_Config.m_ClTranslateWinY);
	else
		Pos = vec2(pScreen->w - s_WindowWidth - 24.0f, pScreen->h - s_WindowHeight - 160.0f);

	if(!m_WasChatActive)
	{
		m_WasChatActive = true;
		m_CursorPos = Pos + vec2(s_WindowWidth / 2.0f, 12.0f);
		m_Dragging = false;
	}

	m_CursorPos.x = std::clamp(m_CursorPos.x, 0.0f, pScreen->w - 1.0f);
	m_CursorPos.y = std::clamp(m_CursorPos.y, 0.0f, pScreen->h - 1.0f);

	const bool MouseDown = Input()->KeyIsPressed(KEY_MOUSE_1);
	m_MouseClicked = MouseDown && !m_MouseDown;

	Ui()->MapScreen();
	RenderWindow(Pos);
	RenderTools()->RenderCursor(m_CursorPos, 24.0f);

	m_MouseDown = MouseDown;
}

void CTranslate::RenderWindow(vec2 Pos)
{
	const CUIRect *pScreen = Ui()->Screen();

	CUIRect Window = {Pos.x, Pos.y, s_WindowWidth, s_WindowHeight};
	CUIRect DragArea = Window;
	DragArea.h = s_TitleHeight;

	if(m_Dragging)
	{
		if(Input()->KeyIsPressed(KEY_MOUSE_1))
		{
			Window.x = m_CursorPos.x - m_DragOffset.x;
			Window.y = m_CursorPos.y - m_DragOffset.y;
		}
		else
		{
			m_Dragging = false;
		}
	}
	else if(m_MouseClicked && DragArea.Inside(m_CursorPos))
	{
		m_Dragging = true;
		m_DragOffset = m_CursorPos - Window.TopLeft();
	}

	Window.x = std::clamp(Window.x, 0.0f, pScreen->w - s_WindowWidth);
	Window.y = std::clamp(Window.y, 0.0f, pScreen->h - s_WindowHeight);
	g_Config.m_ClTranslateWinX = (int)Window.x;
	g_Config.m_ClTranslateWinY = (int)Window.y;

	CUIRect Title, Body = Window;
	Body.HSplitTop(s_TitleHeight, &Title, &Body);

	Window.Draw(ColorRGBA(0.06f, 0.07f, 0.09f, 0.90f), IGraphics::CORNER_ALL, 7.0f);
	Title.Draw(ColorRGBA(0.20f, 0.28f, 0.42f, 0.95f), IGraphics::CORNER_T, 7.0f);
	Ui()->DoLabel(&Title, Localize("Chat translation"), 13.0f, TEXTALIGN_MC);

	CUIRect Content;
	Body.Margin(vec2(8.0f, 8.0f), &Content);

	auto DrawCheckbox = [&](CUIRect &Rect, bool Checked) {
		Rect.Draw(ColorRGBA(0.12f, 0.13f, 0.16f, 0.95f), IGraphics::CORNER_ALL, 3.0f);
		if(Checked)
		{
			CUIRect Tick = Rect;
			Tick.Margin(3.5f, &Tick);
			Tick.Draw(ColorRGBA(0.35f, 0.75f, 0.40f, 1.0f), IGraphics::CORNER_ALL, 2.0f);
		}
	};

	auto DrawPicker = [&](CUIRect &Button, const char *pCode, int Popup) {
		int LanguageIndex = FindLanguage(pCode);
		if(LanguageIndex < 0)
			LanguageIndex = 1;
		const char *pName = Languages()[LanguageIndex].m_pName;

		ColorRGBA Color = ColorRGBA(0.16f, 0.17f, 0.20f, 0.95f);
		if(s_OpenPopup == Popup)
			Color = ColorRGBA(0.26f, 0.40f, 0.60f, 0.95f);
		else if(Button.Inside(m_CursorPos))
			Color = ColorRGBA(0.22f, 0.23f, 0.26f, 0.95f);
		Button.Draw(Color, IGraphics::CORNER_ALL, 4.0f);
		Ui()->DoLabel(&Button, pName, 10.5f, TEXTALIGN_MC);

		if(m_MouseClicked && Button.Inside(m_CursorPos))
		{
			if(s_OpenPopup == Popup)
				s_OpenPopup = -1;
			else
			{
				s_OpenPopup = Popup;
				s_PopupScroll = 0;
			}
		}
	};

	// Master enable
	CUIRect EnableRow, EnableCheck, EnableLabel;
	Content.HSplitTop(16.0f, &EnableRow, &Content);
	EnableRow.VSplitLeft(16.0f, &EnableCheck, &EnableLabel);
	DrawCheckbox(EnableCheck, g_Config.m_ClTranslate);
	EnableLabel.VMargin(2.0f, &EnableLabel);
	Ui()->DoLabel(&EnableLabel, Localize("Enable chat translation"), 11.0f, TEXTALIGN_ML);
	if(m_MouseClicked && EnableRow.Inside(m_CursorPos))
		g_Config.m_ClTranslate ^= 1;

	Content.HSplitTop(3.0f, nullptr, &Content);

	// Received
	CUIRect IncomingRow, IncomingCheck, IncomingRest, IncomingLabel, IncomingButton;
	Content.HSplitTop(18.0f, &IncomingRow, &Content);
	IncomingRow.VSplitLeft(14.0f, &IncomingCheck, &IncomingRest);
	IncomingRest.VSplitRight(s_ButtonWidth, &IncomingLabel, &IncomingButton);
	IncomingCheck.y += 2.0f;
	IncomingCheck.h = 14.0f;
	DrawCheckbox(IncomingCheck, g_Config.m_ClTranslateIncoming);
	IncomingLabel.VMargin(2.0f, &IncomingLabel);
	Ui()->DoLabel(&IncomingLabel, Localize("Received"), 10.5f, TEXTALIGN_ML);
	DrawPicker(IncomingButton, g_Config.m_ClTranslateTarget, 0);
	if(m_MouseClicked && IncomingCheck.Inside(m_CursorPos))
		g_Config.m_ClTranslateIncoming ^= 1;
	if(m_MouseClicked && IncomingLabel.Inside(m_CursorPos))
		g_Config.m_ClTranslateIncoming ^= 1;

	Content.HSplitTop(2.0f, nullptr, &Content);

	// Sent
	CUIRect OutgoingRow, OutgoingCheck, OutgoingRest, OutgoingLabel, OutgoingButton;
	Content.HSplitTop(18.0f, &OutgoingRow, &Content);
	OutgoingRow.VSplitLeft(14.0f, &OutgoingCheck, &OutgoingRest);
	OutgoingRest.VSplitRight(s_ButtonWidth, &OutgoingLabel, &OutgoingButton);
	OutgoingCheck.y += 2.0f;
	OutgoingCheck.h = 14.0f;
	DrawCheckbox(OutgoingCheck, g_Config.m_ClTranslateOutgoing);
	OutgoingLabel.VMargin(2.0f, &OutgoingLabel);
	Ui()->DoLabel(&OutgoingLabel, Localize("Sent"), 10.5f, TEXTALIGN_ML);
	DrawPicker(OutgoingButton, g_Config.m_ClTranslateOutTarget, 1);
	if(m_MouseClicked && OutgoingCheck.Inside(m_CursorPos))
		g_Config.m_ClTranslateOutgoing ^= 1;
	if(m_MouseClicked && OutgoingLabel.Inside(m_CursorPos))
		g_Config.m_ClTranslateOutgoing ^= 1;

	Content.HSplitTop(4.0f, nullptr, &Content);

	// Backend
	CUIRect BackendRow, BackendLabel, BackendButton;
	Content.HSplitTop(18.0f, &BackendRow, &Content);
	BackendRow.VSplitRight(s_ButtonWidth, &BackendLabel, &BackendButton);
	BackendLabel.VMargin(2.0f, &BackendLabel);
	Ui()->DoLabel(&BackendLabel, Localize("Service"), 10.5f, TEXTALIGN_ML);

	int BackendIndex = 0;
	for(int i = 0; i < s_NumBackends; i++)
	{
		if(str_comp_nocase(g_Config.m_ClTranslateBackend, s_apBackendValues[i]) == 0)
		{
			BackendIndex = i;
			break;
		}
	}
	ColorRGBA BackendColor = ColorRGBA(0.16f, 0.17f, 0.20f, 0.95f);
	if(BackendButton.Inside(m_CursorPos))
		BackendColor = ColorRGBA(0.22f, 0.23f, 0.26f, 0.95f);
	BackendButton.Draw(BackendColor, IGraphics::CORNER_ALL, 4.0f);
	Ui()->DoLabel(&BackendButton, s_apBackendNames[BackendIndex], 10.5f, TEXTALIGN_MC);
	if(m_MouseClicked && BackendButton.Inside(m_CursorPos))
	{
		BackendIndex = (BackendIndex + 1) % s_NumBackends;
		str_copy(g_Config.m_ClTranslateBackend, s_apBackendValues[BackendIndex]);
		s_OpenPopup = -1;
	}

	Content.HSplitTop(3.0f, nullptr, &Content);

	CUIRect Hint;
	Content.HSplitTop(12.0f, &Hint, &Content);
	char aHint[128];
	if(!BackendReady())
		str_copy(aHint, Localize("Set cl_translate_key for DeepL"));
	else if(str_comp_nocase(g_Config.m_ClTranslateBackend, "libretranslate") == 0)
		str_copy(aHint, Localize("LibreTranslate endpoint: cl_translate_endpoint"));
	else
		str_copy(aHint, Localize("Ready to translate"));

	Ui()->DoLabel(&Hint, aHint, 9.5f, TEXTALIGN_ML);

	if(s_OpenPopup == 0)
		RenderLanguagePopup(0, IncomingButton);
	else if(s_OpenPopup == 1)
		RenderLanguagePopup(1, OutgoingButton);
}

void CTranslate::RenderLanguagePopup(int Popup, const CUIRect &Anchor)
{
	const CUIRect *pScreen = Ui()->Screen();
	const int FirstIndex = 1;
	const char *pCurrent = Popup == 0 ? g_Config.m_ClTranslateTarget : g_Config.m_ClTranslateOutTarget;
	int SelectedIndex = FindLanguage(pCurrent);
	const int ClampedSelected = std::clamp(SelectedIndex, FirstIndex, NumLanguages() - 1);
	const int NumItems = NumLanguages() - FirstIndex;
	const int Rows = std::min(NumItems, 9);
	const float RowHeight = 18.0f;

	CUIRect PopupRect;
	PopupRect.w = Anchor.w;
	PopupRect.h = Rows * RowHeight;
	PopupRect.x = std::clamp(Anchor.x, 0.0f, pScreen->w - PopupRect.w);
	PopupRect.y = Anchor.y - PopupRect.h - 2.0f;
	if(PopupRect.y < 2.0f)
		PopupRect.y = Anchor.y + Anchor.h + 2.0f;
	PopupRect.y = std::clamp(PopupRect.y, 0.0f, pScreen->h - PopupRect.h);

	if(PopupRect.Inside(m_CursorPos))
	{
		if(Input()->KeyPress(KEY_MOUSE_WHEEL_UP))
			s_PopupScroll--;
		if(Input()->KeyPress(KEY_MOUSE_WHEEL_DOWN))
			s_PopupScroll++;
	}
	s_PopupScroll = std::clamp(s_PopupScroll, 0, std::max(0, NumItems - Rows));

	PopupRect.Draw(ColorRGBA(0.04f, 0.05f, 0.07f, 0.96f), IGraphics::CORNER_ALL, 5.0f);

	bool Selected = false;
	for(int Row = 0; Row < Rows; Row++)
	{
		const int LanguageIndex = FirstIndex + s_PopupScroll + Row;
		if(LanguageIndex >= NumLanguages())
			break;

		CUIRect RowRect = {PopupRect.x, PopupRect.y + Row * RowHeight, PopupRect.w, RowHeight};
		const bool Hover = RowRect.Inside(m_CursorPos);
		if(LanguageIndex == ClampedSelected)
			RowRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.33f), IGraphics::CORNER_NONE, 0.0f);
		else if(Hover)
			RowRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f), IGraphics::CORNER_NONE, 0.0f);
		CUIRect Label = RowRect;
		Label.VMargin(6.0f, &Label);
		Ui()->DoLabel(&Label, Languages()[LanguageIndex].m_pName, 12.0f, TEXTALIGN_ML);

		if(m_MouseClicked && Hover)
		{
			if(Popup == 0)
				str_copy(g_Config.m_ClTranslateTarget, Languages()[LanguageIndex].m_pCode);
			else
				str_copy(g_Config.m_ClTranslateOutTarget, Languages()[LanguageIndex].m_pCode);
			Selected = true;
		}
	}

	if(Selected)
		s_OpenPopup = -1;
	else if(m_MouseClicked && !PopupRect.Inside(m_CursorPos) && !Anchor.Inside(m_CursorPos))
		s_OpenPopup = -1;
}
