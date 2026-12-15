#include <base/dbg.h>
#include <base/mem.h>
#include <base/net.h>
#include <base/secure.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/discord.h>
#include <engine/shared/config.h>

#if defined(CONF_DISCORD)
#if defined(CONF_FAMILY_WINDOWS)
// windows.h pulls in objidl.h, which also defines an IStorage. Rename the COM
// one while including the SDK so it does not clash with the engine's IStorage.
#define IStorage SaguasDiscordIStorage
#endif
#include <discord_game_sdk.h>
#if defined(CONF_FAMILY_WINDOWS)
#undef IStorage
#endif

typedef enum EDiscordResult(DISCORD_API *FDiscordCreate)(DiscordVersion, struct DiscordCreateParams *, struct IDiscordCore **);

#if defined(CONF_DISCORD_DYNAMIC)
#include <dlfcn.h>
static FDiscordCreate GetDiscordCreate()
{
	void *pSdk = dlopen("discord_game_sdk.so", RTLD_NOW);
	if(!pSdk)
	{
		return nullptr;
	}
	return (FDiscordCreate)dlsym(pSdk, "DiscordCreate");
}
#else
static FDiscordCreate GetDiscordCreate()
{
	return DiscordCreate;
}
#endif

static bool ParseDiscordAppId(int64_t *pAppId)
{
	// Discord snowflake IDs are 17 to 19 decimal digits long. Requiring the
	// full length avoids initializing the SDK with a half-typed ID from the
	// settings edit box.
	const char *pStr = g_Config.m_SgDiscordAppId;
	const int Length = str_length(pStr);
	if(Length < 17 || Length > 19)
		return false;
	for(int i = 0; i < Length; i++)
	{
		if(pStr[i] < '0' || pStr[i] > '9')
			return false;
	}
	*pAppId = str_toint64_base(pStr);
	return *pAppId > 0;
}

class CDiscord : public IDiscord
{
	DiscordActivity m_Activity;
	bool m_UpdateActivity = false;
	int64_t m_LastActivityUpdate = 0;
	int64_t m_NextInitAttempt = 0;
	int64_t m_LastErrorLog = -1;

	IDiscordCore *m_pCore = nullptr;
	IDiscordActivityEvents m_ActivityEvents;
	IDiscordActivityManager *m_pActivityManager = nullptr;
	FDiscordCreate m_pfnDiscordCreate;

	void SetOfflineActivity()
	{
		mem_zero(&m_Activity, sizeof(m_Activity));

		str_copy(m_Activity.assets.large_image, "saguas_logo");
		str_copy(m_Activity.assets.large_text, "Saguas");
		m_Activity.timestamps.start = time_timestamp();
		str_copy(m_Activity.details, "Offline");
		m_Activity.instance = false;

		m_UpdateActivity = true;
	}

	bool InitCore()
	{
		int64_t AppId;
		if(!ParseDiscordAppId(&AppId))
			return false;

		mem_zero(&m_ActivityEvents, sizeof(m_ActivityEvents));
		m_ActivityEvents.on_activity_join = &CDiscord::OnActivityJoin;
		m_pActivityManager = nullptr;

		DiscordCreateParams Params;
		DiscordCreateParamsSetDefault(&Params);

		Params.client_id = AppId;
		Params.flags = EDiscordCreateFlags::DiscordCreateFlags_NoRequireDiscord;
		Params.event_data = this;
		Params.activity_events = &m_ActivityEvents;

		const int Result = m_pfnDiscordCreate(DISCORD_VERSION, &Params, &m_pCore);
		if(Result != DiscordResult_Ok)
		{
			m_pCore = nullptr;
			if(m_LastErrorLog < 0 || time_get() > m_LastErrorLog + time_freq() * 60)
			{
				m_LastErrorLog = time_get();
				dbg_msg("discord", "error initializing discord instance, error=%d", Result);
			}
			return false;
		}

		m_pActivityManager = m_pCore->get_activity_manager(m_pCore);

		// which application to launch when joining activity
		m_pActivityManager->register_command(m_pActivityManager, CONNECTLINK_DOUBLE_SLASH);
		m_pActivityManager->register_steam(m_pActivityManager, 412220); // steam id

		dbg_msg("discord", "rich presence initialized for application %lld", static_cast<long long>(AppId));
		return true;
	}

public:
	CDiscord(FDiscordCreate pfnDiscordCreate) :
		m_pfnDiscordCreate(pfnDiscordCreate)
	{
		SetOfflineActivity();
	}

	void Update() override
	{
		if(!m_pCore)
		{
			if(time_get() < m_NextInitAttempt)
				return;
			// retry so opening Discord after the client still enables the activity
			m_NextInitAttempt = time_get() + time_freq() * 10;
			if(!InitCore())
				return;
		}

		// update every 5 seconds, rate limit is 5 updates per 20 seconds
		if(m_UpdateActivity && time_get() > m_LastActivityUpdate + time_freq() * 5)
		{
			m_UpdateActivity = false;
			m_LastActivityUpdate = time_get();

			m_pActivityManager->update_activity(m_pActivityManager, &m_Activity, nullptr, nullptr);
		}

		m_pCore->run_callbacks(m_pCore);
	}

	void ClearGameInfo() override
	{
		SetOfflineActivity();
	}

	void SetGameInfo(const CServerInfo &ServerInfo, bool Registered) override
	{
		mem_zero(&m_Activity, sizeof(m_Activity));

		str_copy(m_Activity.assets.large_image, "saguas_logo");
		str_copy(m_Activity.assets.large_text, "Saguas");
		m_Activity.timestamps.start = time_timestamp();
		str_copy(m_Activity.name, "Online");
		m_Activity.instance = true;

		str_copy(m_Activity.details, ServerInfo.m_aName);
		str_copy(m_Activity.state, ServerInfo.m_aMap);
		m_Activity.party.size.current_size = ServerInfo.m_NumClients;
		m_Activity.party.size.max_size = ServerInfo.m_MaxClients;
		// private makes it so the game isn't public to join, but there's 'Ask to Join' button instead
		m_Activity.party.privacy = Registered ? DiscordActivityPartyPrivacy_Public : DiscordActivityPartyPrivacy_Private;

		if(!Registered)
		{
			// private parties have random id to not leak the server ip
			char aPartyId[sizeof(m_Activity.party.id)];
			secure_random_password(aPartyId, sizeof(aPartyId), 64);
			str_copy(m_Activity.party.id, aPartyId);
		}
		UpdateServerIp(ServerInfo);

		m_UpdateActivity = true;
	}

	void UpdateServerInfo(const CServerInfo &ServerInfo) override
	{
		if(!m_Activity.instance)
			return;

		UpdateServerIp(ServerInfo);

		str_copy(m_Activity.details, ServerInfo.m_aName);
		str_copy(m_Activity.state, ServerInfo.m_aMap);
		m_Activity.party.size.max_size = ServerInfo.m_MaxClients;
		m_UpdateActivity = true;
	}

	void UpdatePlayerCount(int Count) override
	{
		if(!m_Activity.instance)
			return;

		if(m_Activity.party.size.current_size == Count)
			return;

		m_Activity.party.size.current_size = Count;
		m_UpdateActivity = true;
	}

	void UpdateServerIp(const CServerInfo &ServerInfo)
	{
		if(!m_Activity.instance)
			return;

		// secret is only shared when player is joining the game, or when they are invited for private games
		if(str_length(ServerInfo.m_aAddress) < (int)sizeof(m_Activity.secrets.join))
		{
			str_copy(m_Activity.secrets.join, ServerInfo.m_aAddress);
		}
		else
		{
			char aAddr[NETADDR_MAXSTRSIZE];
			net_addr_str(&ServerInfo.m_aAddresses[0], aAddr, sizeof(aAddr), true);
			str_copy(m_Activity.secrets.join, aAddr);
		}

		if(m_Activity.party.privacy == DiscordActivityPartyPrivacy_Public)
		{
			// id is sha256, because it didn't work with the ':' character
			char aPartyId[SHA256_MAXSTRSIZE];
			SHA256_DIGEST PartyIdSha256 = sha256(m_Activity.secrets.join, str_length(m_Activity.secrets.join));
			sha256_str(PartyIdSha256, aPartyId, sizeof(aPartyId));
			str_copy(m_Activity.party.id, aPartyId);
		}
	}

	static void DISCORD_CALLBACK OnActivityJoin(void *pEventData, const char *pSecret)
	{
		CDiscord *pSelf = static_cast<CDiscord *>(pEventData);
		IClient *pClient = pSelf->Kernel()->RequestInterface<IClient>();
		pClient->Connect(pSecret);
	}
};

static IDiscord *CreateDiscordImpl()
{
	FDiscordCreate pfnDiscordCreate = GetDiscordCreate();
	if(!pfnDiscordCreate)
	{
		return nullptr;
	}
	return new CDiscord(pfnDiscordCreate);
}
#else
static IDiscord *CreateDiscordImpl()
{
	return nullptr;
}
#endif

class CDiscordStub : public IDiscord
{
	void Update() override {}
	void ClearGameInfo() override {}
	void SetGameInfo(const CServerInfo &ServerInfo, bool Registered) override {}
	void UpdateServerInfo(const CServerInfo &ServerInfo) override {}
	void UpdatePlayerCount(int Count) override {}
};

IDiscord *CreateDiscord()
{
	IDiscord *pDiscord = CreateDiscordImpl();
	if(pDiscord)
	{
		return pDiscord;
	}
	return new CDiscordStub();
}
