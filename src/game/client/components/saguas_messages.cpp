/* Messages of the SAGUAS team, sent from the panel of the achievements server. */

#include "saguas_messages.h"

#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/http.h>
#include <engine/shared/config.h>
#include <engine/shared/json.h>

#include <game/client/gameclient.h>
#include <game/version.h>

#include <algorithm>
#include <climits>

namespace
{
	constexpr int REQUEST_SECONDS = 60;
	// The chat is cleared while connecting.
	constexpr int FIRST_REQUEST_SECONDS = 3;
} // namespace

CSaguasMessages::~CSaguasMessages()
{
	if(m_pRequest)
		m_pRequest->Abort();
}

void CSaguasMessages::OnStateChange(int NewState, int OldState)
{
	if(NewState == IClient::STATE_ONLINE)
		m_NextRequest = std::max(m_NextRequest, time_get() + FIRST_REQUEST_SECONDS * time_freq());
}

void CSaguasMessages::OnUpdate()
{
	const bool Visible = Client()->State() == IClient::STATE_ONLINE && g_Config.m_SgMessages != 0 &&
			     g_Config.m_ClShowChat != 0 && !GameClient()->m_SaguasFocus.HideChat();
	if(!Visible)
	{
		// Not marked as read, so it comes again once the chat is visible.
		if(m_pRequest)
			m_pRequest->Abort();
		m_pRequest.reset();
		return;
	}

	if(m_pRequest)
	{
		if(m_pRequest->Done())
			HandleResponse();
	}
	else if(time_get() >= m_NextRequest && GameClient()->m_SaguasAccount.IsConfigured())
		Ask();
}

void CSaguasMessages::Ask()
{
	m_NextRequest = time_get() + REQUEST_SECONDS * time_freq();
	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "%s/v1/messages?version=%s&after=%d", g_Config.m_SgAccountUrl, SAGUAS_VERSION, g_Config.m_SgMessagesLast);
	std::shared_ptr<IHttpRequest> pRequest = HttpGet(aUrl);
	pRequest->Timeout(CTimeout{10000, 20000, 500, 10});
	pRequest->MaxResponseSize(16 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::NONE);
	pRequest->AllowHttp(str_startswith(aUrl, "http://127.0.0.1:") != nullptr);
	GameClient()->Http()->Run(pRequest);
	m_pRequest = pRequest;
}

void CSaguasMessages::HandleResponse()
{
	const std::shared_ptr<IHttpRequest> pRequest = m_pRequest;
	m_pRequest.reset();
	json_value *pJson = pRequest->State() == EHttpState::DONE ? pRequest->ResultJson() : nullptr;
	const json_value *pMessages = pJson != nullptr && pJson->type == json_object ? json_object_get(pJson, "messages") : nullptr;
	const int Num = pMessages != nullptr && pMessages->type == json_array ? json_array_length(pMessages) : 0;
	for(int i = 0; i < Num; i++)
	{
		const json_value *pMessage = json_array_get(pMessages, i);
		if(pMessage->type != json_object)
			continue;
		const json_value *pId = json_object_get(pMessage, "id");
		const json_value *pText = json_object_get(pMessage, "text");
		if(pId->type != json_integer || pText->type != json_string || pId->u.integer <= g_Config.m_SgMessagesLast || pId->u.integer > INT_MAX)
			continue;
		g_Config.m_SgMessagesLast = (int)pId->u.integer;
		char aLine[1024];
		str_format(aLine, sizeof(aLine), "[SAGUAS] %s", json_string_get(pText));
		str_sanitize_cc(aLine);
		GameClient()->m_Chat.AddSaguasLine(aLine);
	}
	if(pJson != nullptr)
		json_value_free(pJson);
}
