#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_ACCOUNT_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_ACCOUNT_H

#include <base/types.h>

#include <engine/shared/json.h>

#include <game/client/component.h>

#include <memory>
#include <string>
#include <vector>

class IHttpRequest;

/*
 * Discord login and KoG achievements.
 *
 * The achievements server does the Discord login in the browser and gives the
 * roles. The client never sees a Discord token, only a session of that server.
 */
class CSaguasAccount : public CComponent
{
public:
	enum class ELogin
	{
		LOGGED_OUT,
		STARTING,
		WAITING, // for the player to finish in the browser
		LOGGED_IN,
	};

	struct SAchievement
	{
		std::string m_Name;
		std::string m_Description;
		int m_Progress = 0;
		int m_Target = 1;
		bool m_Unlocked = false;
		bool m_HasRole = false;
		bool m_RoleGiven = false;
	};

	CSaguasAccount() = default;
	~CSaguasAccount() override;
	int Sizeof() const override { return sizeof(*this); }

	CSaguasAccount(const CSaguasAccount &) = delete;
	CSaguasAccount &operator=(const CSaguasAccount &) = delete;

	void OnInit() override;
	void OnUpdate() override;
	void OnMessage(int MsgType, void *pRawMsg) override;

	bool IsConfigured() const;
	ELogin Login() const { return m_Login; }
	bool IsLoaded() const { return m_Loaded; }
	bool IsBusy() const { return m_pRequest != nullptr || m_WaitingForKog; }

	void StartLogin();
	void CancelLogin();
	void OpenLoginPage() const;
	void OpenInvite() const;
	void Logout();
	// Links the name on the first call. Later calls refresh the progress.
	void Sync(const char *pKogName);

	const char *LoginCode() const { return m_LoginCode.c_str(); }
	const char *Name() const { return m_Name.c_str(); }
	const char *KogName() const { return m_KogName.c_str(); }
	const char *Error() const { return m_aError; }
	bool NotMember() const { return m_NotMember; }
	bool RoleError() const { return m_RoleError; }
	bool HasInvite() const { return !m_Invite.empty(); }
	const std::vector<SAchievement> &Achievements() const { return m_vAchievements; }

private:
	enum class ERequest
	{
		START,
		POLL,
		ACCOUNT,
		SYNC,
	};

	void Send(ERequest Type, const char *pPath, const char *pJsonBody);
	void HandleResponse();
	void ReadAccount(const json_value *pJson);
	void ForgetSession();
	void SetError(const char *pText);
	void SendKogProfile();

	std::shared_ptr<IHttpRequest> m_pRequest;
	ERequest m_RequestType = ERequest::ACCOUNT;

	ELogin m_Login = ELogin::LOGGED_OUT;
	std::string m_Token;
	std::string m_LoginId;
	std::string m_LoginSecret;
	std::string m_LoginCode;
	int64_t m_NextPoll = 0;
	int64_t m_LoginDeadline = 0;

	bool m_Loaded = false;
	bool m_WaitingForKog = false;
	int64_t m_NextSync = 0;
	std::string m_Name;
	std::string m_KogName;
	std::string m_Invite;
	bool m_NotMember = false;
	bool m_RoleError = false;
	std::vector<SAchievement> m_vAchievements;
	char m_aError[192] = "";
};

#endif
