/* Discord login and KoG achievements through the SAGUAS achievements server. */

#include "saguas_account.h"

#include <base/io.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/http.h>
#include <engine/shared/config.h>
#include <engine/storage.h>

#include <generated/protocol.h>

#include <game/client/gameclient.h>
#include <game/localization.h>

#include <algorithm>
#include <cstdlib>

namespace
{
	// Not in the settings file, because players share that file with others.
	constexpr const char *SESSION_FILE = "saguas_session.txt";
	constexpr int POLL_SECONDS = 3;
	constexpr int SYNC_SECONDS = 15 * 60;
	constexpr int RETRY_SECONDS = 60;
	// kog.tw needs a moment to list a new finish.
	constexpr int SYNC_AFTER_FINISH_SECONDS = 60;

	int64_t InSeconds(int Seconds)
	{
		return time_get() + (int64_t)Seconds * time_freq();
	}

	bool IsHex(const std::string &Text, size_t Length)
	{
		return Text.size() == Length && Text.find_first_not_of("0123456789abcdef") == std::string::npos;
	}

	bool IsLocalServer()
	{
		return str_startswith(g_Config.m_SgAccountUrl, "http://127.0.0.1:") != nullptr;
	}

	const json_value *Field(const json_value *pObject, const char *pKey)
	{
		return pObject != nullptr && pObject->type == json_object ? json_object_get(pObject, pKey) : nullptr;
	}

	std::string StringField(const json_value *pObject, const char *pKey)
	{
		const json_value *pValue = Field(pObject, pKey);
		return pValue != nullptr && pValue->type == json_string ? json_string_get(pValue) : "";
	}

	int IntField(const json_value *pObject, const char *pKey)
	{
		const json_value *pValue = Field(pObject, pKey);
		return pValue != nullptr && pValue->type == json_integer ? (int)pValue->u.integer : 0;
	}

	bool BoolField(const json_value *pObject, const char *pKey)
	{
		const json_value *pValue = Field(pObject, pKey);
		return pValue != nullptr && pValue->type == json_boolean && pValue->u.boolean != 0;
	}
} // namespace

CSaguasAccount::~CSaguasAccount()
{
	if(m_pRequest)
		m_pRequest->Abort();
}

bool CSaguasAccount::IsConfigured() const
{
	return str_startswith(g_Config.m_SgAccountUrl, "https://") != nullptr || IsLocalServer();
}

void CSaguasAccount::OnInit()
{
	char *pToken = Storage()->ReadFileStr(SESSION_FILE, IStorage::TYPE_SAVE);
	if(pToken == nullptr)
		return;
	m_Token = pToken;
	free(pToken);
	if(IsHex(m_Token, 64))
		m_Login = ELogin::LOGGED_IN;
	else
		m_Token.clear();
}

void CSaguasAccount::SetError(const char *pText)
{
	str_copy(m_aError, pText, sizeof(m_aError));
}

void CSaguasAccount::Send(ERequest Type, const char *pPath, const char *pJsonBody)
{
	if(m_pRequest)
		m_pRequest->Abort();

	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "%s%s", g_Config.m_SgAccountUrl, pPath);
	std::shared_ptr<IHttpRequest> pRequest = pJsonBody != nullptr ? HttpPostJson(aUrl, pJsonBody) : HttpGet(aUrl);
	pRequest->Timeout(CTimeout{10000, 20000, 500, 10});
	pRequest->MaxResponseSize(256 * 1024);
	pRequest->WriteToMemory();
	pRequest->LogProgress(HTTPLOG::FAILURE);
	pRequest->FailOnErrorStatus(false);
	pRequest->AllowHttp(IsLocalServer());
	if(Type != ERequest::START && Type != ERequest::POLL)
	{
		char aHeader[128];
		str_format(aHeader, sizeof(aHeader), "Authorization: Bearer %s", m_Token.c_str());
		pRequest->Header(aHeader);
	}
	GameClient()->Http()->Run(pRequest);
	m_pRequest = pRequest;
	m_RequestType = Type;
}

void CSaguasAccount::StartLogin()
{
	if(!IsConfigured() || m_Login != ELogin::LOGGED_OUT)
		return;
	SetError("");
	m_Login = ELogin::STARTING;
	Send(ERequest::START, "/v1/login/start", "{}");
}

void CSaguasAccount::CancelLogin()
{
	if(m_Login != ELogin::STARTING && m_Login != ELogin::WAITING)
		return;
	if(m_pRequest)
		m_pRequest->Abort();
	m_pRequest.reset();
	m_LoginSecret.clear();
	m_Login = ELogin::LOGGED_OUT;
}

void CSaguasAccount::OpenLoginPage() const
{
	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "%s/login?id=%s", g_Config.m_SgAccountUrl, m_LoginId.c_str());
	Client()->ViewLink(aUrl);
}

void CSaguasAccount::OpenInvite() const
{
	Client()->ViewLink(m_Invite.c_str());
}

void CSaguasAccount::Logout()
{
	if(m_Login != ELogin::LOGGED_IN)
		return;
	// The answer does not matter: the session is removed here in any case.
	Send(ERequest::ACCOUNT, "/v1/logout", "{}");
	m_pRequest.reset();
	SetError("");
	ForgetSession();
}

void CSaguasAccount::ForgetSession()
{
	m_Token.clear();
	Storage()->RemoveFile(SESSION_FILE, IStorage::TYPE_SAVE);
	m_Login = ELogin::LOGGED_OUT;
	m_Loaded = false;
	m_WaitingForKog = false;
	m_NextSync = 0;
	m_Name.clear();
	m_KogName.clear();
	m_NotMember = false;
	m_RoleError = false;
	m_vAchievements.clear();
}

void CSaguasAccount::Sync(const char *pKogName)
{
	if(m_Login != ELogin::LOGGED_IN || IsBusy())
		return;
	SetError("");
	m_NextSync = InSeconds(m_Loaded ? SYNC_SECONDS : RETRY_SECONDS);
	if(m_Loaded)
		m_WaitingForKog = GameClient()->m_SaguasKogAccount.Search(pKogName);
	else
		Send(ERequest::ACCOUNT, "/v1/me", nullptr);
}

void CSaguasAccount::OnMessage(int MsgType, void *pRawMsg)
{
	if(m_KogName.empty() || Client()->State() != IClient::STATE_ONLINE)
		return;
	bool Finished = false;
	if(MsgType == NETMSGTYPE_SV_RACEFINISH)
		Finished = ((const CNetMsg_Sv_RaceFinish *)pRawMsg)->m_ClientId == GameClient()->m_aLocalIds[g_Config.m_ClDummy];
	else if(MsgType == NETMSGTYPE_SV_DDRACETIME || MsgType == NETMSGTYPE_SV_DDRACETIMELEGACY)
		Finished = ((const CNetMsg_Sv_DDRaceTime *)pRawMsg)->m_Finish != 0;
	if(Finished)
		m_NextSync = std::min(m_NextSync, InSeconds(SYNC_AFTER_FINISH_SECONDS));
}

void CSaguasAccount::OnUpdate()
{
	if(!IsConfigured())
		return;

	if(m_pRequest && m_pRequest->Done())
		HandleResponse();

	if(m_WaitingForKog)
	{
		const CSaguasKog &Kog = GameClient()->m_SaguasKogAccount;
		if(Kog.Status() == CSaguasKog::EStatus::DONE)
		{
			m_WaitingForKog = false;
			SendKogProfile();
		}
		else if(Kog.Status() != CSaguasKog::EStatus::LOADING)
		{
			m_WaitingForKog = false;
			SetError(Kog.StatusText());
		}
	}

	if(m_Login == ELogin::WAITING && !m_pRequest && time_get() >= m_NextPoll)
	{
		if(time_get() >= m_LoginDeadline)
		{
			CancelLogin();
			SetError(Localize("The login expired. Try again."));
			return;
		}
		char aBody[128];
		str_format(aBody, sizeof(aBody), "{\"secret\":\"%s\"}", m_LoginSecret.c_str());
		Send(ERequest::POLL, "/v1/login/poll", aBody);
	}

	if(m_Login == ELogin::LOGGED_IN && !IsBusy() && time_get() >= m_NextSync && (!m_Loaded || !m_KogName.empty()))
		Sync(m_KogName.c_str());
}

void CSaguasAccount::SendKogProfile()
{
	const CSaguasKog::SProfile &Profile = GameClient()->m_SaguasKogAccount.Profile();
	char aName[256];
	EscapeJson(aName, sizeof(aName), Profile.m_aName);
	char aBody[1024];
	str_format(aBody, sizeof(aBody), "{\"player\":\"%s\",\"stats\":{\"points\":%d,\"maps\":%d", aName, Profile.m_Points, Profile.m_MapsFinished);
	for(int i = 0; i < Profile.m_NumCategories; i++)
	{
		char aCategory[64];
		str_format(aCategory, sizeof(aCategory), ",\"%s\":%d", Profile.m_aCategories[i].m_aName, Profile.m_aCategories[i].m_Points);
		str_append(aBody, aCategory);
	}
	str_append(aBody, "}}");
	Send(ERequest::SYNC, "/v1/sync", aBody);
}

void CSaguasAccount::HandleResponse()
{
	const std::shared_ptr<IHttpRequest> pRequest = m_pRequest;
	const ERequest Type = m_RequestType;
	m_pRequest.reset();

	const bool Answered = pRequest->State() == EHttpState::DONE;
	json_value *pJson = Answered ? pRequest->ResultJson() : nullptr;
	const std::string Error = StringField(pJson, "error");
	const bool Success = pJson != nullptr && pRequest->StatusCode() == 200;

	if(Type == ERequest::START)
	{
		m_LoginId = StringField(pJson, "id");
		m_LoginSecret = StringField(pJson, "secret");
		m_LoginCode = StringField(pJson, "code");
		if(Success && IsHex(m_LoginId, 32) && IsHex(m_LoginSecret, 64))
		{
			m_Login = ELogin::WAITING;
			m_NextPoll = InSeconds(POLL_SECONDS);
			m_LoginDeadline = InSeconds(std::clamp(IntField(pJson, "expires_in"), 60, 3600));
			OpenLoginPage();
		}
		else
		{
			m_Login = ELogin::LOGGED_OUT;
			SetError(Localize("The achievements server did not answer. Try again later."));
		}
	}
	else if(Type == ERequest::POLL)
	{
		const std::string Token = StringField(pJson, "token");
		m_NextPoll = InSeconds(POLL_SECONDS);
		if(Success && IsHex(Token, 64))
		{
			m_Token = Token;
			m_LoginSecret.clear();
			m_Login = ELogin::LOGGED_IN;
			m_NextSync = 0;
			IOHANDLE File = Storage()->OpenFile(SESSION_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
			if(File)
			{
				io_write(File, m_Token.c_str(), m_Token.size());
				io_close(File);
			}
		}
		else if(Error == "denied" || Error == "expired")
		{
			CancelLogin();
			SetError(Error == "denied" ? Localize("You cancelled the login on Discord.") : Localize("The login expired. Try again."));
		}
		// Anything else is pending or a network problem: ask again until the deadline.
	}
	else if(Success)
	{
		ReadAccount(pJson);
		// Update the progress right after the account was loaded.
		if(Type == ERequest::ACCOUNT)
			m_NextSync = 0;
	}
	else if(Error == "unauthorized")
	{
		ForgetSession();
		SetError(Localize("Your session ended. Log in again."));
	}
	else if(Error == "name_taken")
		SetError(Localize("This KoG name is already linked to another Discord account."));
	else if(Error == "other_name_linked")
		SetError(Localize("Your account is already linked to another KoG name."));
	else if(Error == "too_fast")
		SetError(Localize("Wait a few seconds before updating again."));
	else
		SetError(Localize("The achievements server did not answer. Try again later."));

	if(pJson != nullptr)
		json_value_free(pJson);
}

void CSaguasAccount::ReadAccount(const json_value *pJson)
{
	m_Loaded = true;
	m_Name = StringField(pJson, "name");
	m_KogName = StringField(pJson, "kog_name");
	m_Invite = StringField(pJson, "invite");
	if(str_startswith(m_Invite.c_str(), "https://discord.gg/") == nullptr)
		m_Invite.clear();
	const std::string Roles = StringField(pJson, "roles");
	m_NotMember = Roles == "not_member";
	m_RoleError = Roles == "error";

	m_vAchievements.clear();
	const json_value *pList = Field(pJson, "achievements");
	for(int i = 0; pList != nullptr && pList->type == json_array && i < std::min((int)json_array_length(pList), 100); i++)
	{
		const json_value *pEntry = json_array_get(pList, i);
		SAchievement Achievement;
		Achievement.m_Name = StringField(pEntry, "name");
		Achievement.m_Description = StringField(pEntry, "description");
		Achievement.m_Progress = IntField(pEntry, "progress");
		Achievement.m_Target = std::max(1, IntField(pEntry, "target"));
		Achievement.m_Unlocked = BoolField(pEntry, "unlocked");
		Achievement.m_HasRole = BoolField(pEntry, "has_role");
		Achievement.m_RoleGiven = BoolField(pEntry, "role_given");
		m_vAchievements.push_back(Achievement);
	}

	const json_value *pNew = Field(pJson, "new");
	for(int i = 0; pNew != nullptr && pNew->type == json_array && i < std::min((int)json_array_length(pNew), 100); i++)
	{
		const json_value *pName = json_array_get(pNew, i);
		if(pName->type != json_string)
			continue;
		char aText[256];
		str_format(aText, sizeof(aText), Localize("Achievement unlocked: %s"), json_string_get(pName));
		GameClient()->m_Chat.Echo(aText);
	}
}
