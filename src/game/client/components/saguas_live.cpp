/* Automatic public chat message about your Twitch stream. */

#include "saguas_live.h"

#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/http.h>
#include <engine/shared/config.h>
#include <engine/shared/json.h>

#include <game/client/gameclient.h>
#include <game/localization.h>

namespace
{
	constexpr int REQUEST_SECONDS = 120;
	// An old answer does not count, the stream may be over.
	constexpr int ANSWER_VALID_SECONDS = 360;
	constexpr int JOIN_SECONDS = 20;
	constexpr int MANUAL_SECONDS = 60;
} // namespace

CSaguasLive::~CSaguasLive()
{
	if(m_pRequest)
		m_pRequest->Abort();
}

void CSaguasLive::OnConsoleInit()
{
	Console()->Register("saguas_send_live", "", CFGFLAG_CLIENT, ConSend, this, "Send the message about your Twitch stream in the public chat");
}

void CSaguasLive::ConSend(IConsole::IResult *pResult, void *pUserData)
{
	static_cast<CSaguasLive *>(pUserData)->SendNow();
}

void CSaguasLive::OnStateChange(int NewState, int OldState)
{
	if(NewState == IClient::STATE_ONLINE)
		m_JoinTime = time_get();
}

void CSaguasLive::Message(char *pBuf, int BufSize) const
{
	pBuf[0] = '\0';
	const char *pChannel = GameClient()->m_SaguasTwitch.Channel();
	if(pChannel[0] == '\0')
		return;
	const char *pText = g_Config.m_SgLiveMessage;
	// A slash at the start would run a command on the server.
	while(*pText == '/' || *pText == ' ')
		pText++;
	str_format(pBuf, BufSize, "%s twitch.tv/%s", pText[0] != '\0' ? pText : Localize("I am live on Twitch!"), pChannel);
	str_sanitize_cc(pBuf);
}

bool CSaguasLive::CanSendNow() const
{
	return Client()->State() == IClient::STATE_ONLINE && GameClient()->m_SaguasTwitch.Channel()[0] != '\0' &&
	       (m_LastSent == 0 || time_get() - m_LastSent >= MANUAL_SECONDS * time_freq());
}

void CSaguasLive::SendNow()
{
	if(!CanSendNow())
		return;
	char aMessage[256];
	Message(aMessage, sizeof(aMessage));
	m_LastSent = time_get();
	GameClient()->m_Chat.SendChat(0, aMessage);
}

bool CSaguasLive::HasListeners() const
{
	for(const CNetObj_PlayerInfo *pInfo : GameClient()->m_Snap.m_apPlayerInfos)
	{
		if(pInfo != nullptr && pInfo->m_ClientId != GameClient()->m_aLocalIds[0] && pInfo->m_ClientId != GameClient()->m_aLocalIds[1])
			return true;
	}
	return false;
}

void CSaguasLive::OnUpdate()
{
	const char *pChannel = GameClient()->m_SaguasTwitch.Channel();
	const bool Active = g_Config.m_SgLive != 0 && pChannel[0] != '\0' && Client()->State() == IClient::STATE_ONLINE;
	if(!Active || str_comp(m_aChannel, pChannel) != 0)
	{
		if(m_pRequest)
			m_pRequest->Abort();
		m_pRequest.reset();
		if(str_comp(m_aChannel, pChannel) != 0 || g_Config.m_SgLive == 0)
		{
			str_copy(m_aChannel, pChannel);
			m_State = EState::UNKNOWN;
			m_NextRequest = 0;
		}
		return;
	}

	const int64_t Now = time_get();
	if(m_pRequest)
	{
		if(m_pRequest->Done())
			HandleResponse();
	}
	else if(Now >= m_NextRequest)
	{
		Ask();
	}

	if(m_State != EState::UNKNOWN && Now - m_LastAnswer > ANSWER_VALID_SECONDS * time_freq())
		m_State = EState::UNKNOWN;

	if(m_State == EState::LIVE && Now - m_JoinTime >= JOIN_SECONDS * time_freq() &&
		(m_LastSent == 0 || Now - m_LastSent >= (int64_t)g_Config.m_SgLiveInterval * 60 * time_freq()) && HasListeners())
	{
		SendNow();
	}
}

void CSaguasLive::Ask()
{
	m_NextRequest = time_get() + REQUEST_SECONDS * time_freq();
	const bool Test = str_startswith(g_Config.m_SgLiveTestUrl, "http://127.0.0.1:") != nullptr;
	char aUrl[256];
	str_format(aUrl, sizeof(aUrl), "%s/v2/twitch/user?login=%s", Test ? g_Config.m_SgLiveTestUrl : "https://api.ivr.fi", m_aChannel);
	std::shared_ptr<IHttpRequest> pRequest = HttpGet(aUrl);
	pRequest->Timeout(CTimeout{10000, 20000, 500, 10});
	pRequest->MaxResponseSize(1024 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::NONE);
	pRequest->AllowHttp(Test);
	GameClient()->Http()->Run(pRequest);
	m_pRequest = pRequest;
}

void CSaguasLive::HandleResponse()
{
	const std::shared_ptr<IHttpRequest> pRequest = m_pRequest;
	m_pRequest.reset();
	json_value *pJson = pRequest->State() == EHttpState::DONE ? pRequest->ResultJson() : nullptr;
	if(pJson == nullptr)
		return;
	if(pJson->type == json_array)
	{
		const json_value *pUser = json_array_length(pJson) > 0 ? json_array_get(pJson, 0) : nullptr;
		const json_value *pStream = pUser != nullptr && pUser->type == json_object ? json_object_get(pUser, "stream") : nullptr;
		m_State = pStream != nullptr && pStream->type == json_object ? EState::LIVE : EState::OFFLINE;
		m_LastAnswer = time_get();
	}
	json_value_free(pJson);
}
