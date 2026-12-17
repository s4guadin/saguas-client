#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_KOG_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_KOG_H

#include <base/types.h>

#include <game/client/component.h>

#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

class IHttpRequest;

/* Saguas player stats: DDNet profiles (ddnet.org/players/?json2=) and KoG
 * profiles (kog.tw api.php), individual or team comparison. */
class CSaguasKog : public CComponent
{
public:
	enum class EStatus
	{
		IDLE,
		LOADING,
		DONE,
		NOT_FOUND,
		ERROR,
		EMPTY,
	};

	enum class ESource
	{
		DDNET = 0,
		KOG = 1,
	};

	struct SCategory
	{
		char m_aName[32] = "";
		int m_Points = 0;
		int m_Total = 0;
		int m_Rank = 0;
	};

	struct SFinish
	{
		char m_aMap[64] = "";
		char m_aType[32] = "";
		float m_Time = 0.0f;
		int m_Count = 0;
	};

	struct STeammate
	{
		char m_aName[64] = "";
		int m_Finishes = 0;
	};

	struct SMapEntry
	{
		char m_aName[64] = "";
		char m_aCategory[24] = "";
		int m_Points = 0;
	};

	struct SProfile
	{
		ESource m_Source = ESource::DDNET;
		bool m_Valid = false;
		char m_aName[64] = "";
		char m_aCountry[8] = "";
		int m_Rank = 0;
		int m_Points = 0;
		int m_TotalPoints = 0;
		int m_TeamRank = 0;
		int m_TeamPoints = 0;
		int m_FixedPoints = 0;
		int m_SeasonPoints = 0;
		double m_PvPPoints = 0.0;
		int64_t m_TimeWasted = 0;
		int m_MapsFinished = 0;
		int m_NumCategories = 0;
		SCategory m_aCategories[16];
		int m_NumFinishes = 0;
		SFinish m_aFinishes[12];
		int m_NumTeammates = 0;
		STeammate m_aTeammates[10];
		std::vector<SMapEntry> m_vUnfinished;
	};

	CSaguasKog() = default;
	~CSaguasKog() override;
	int Sizeof() const override { return sizeof(*this); }

	CSaguasKog(const CSaguasKog &) = delete;
	CSaguasKog &operator=(const CSaguasKog &) = delete;

	// Individual profile. Source and view mode come from g_Config.
	bool Search(const char *pPlayer);
	bool Refresh();
	void OnSourceChanged();

	EStatus Status() const { return m_Status; }
	const char *StatusText() const { return m_aStatusText; }
	const char *Query() const { return m_aQuery; }
	const SProfile &Profile() const { return m_Profile; }
	const SProfile *CachedProfile(ESource Source, const char *pPlayer) const;

	// Team comparison of common unfinished maps.
	void TeamAdd(const char *pPlayer);
	void TeamRemove(int Index);
	void TeamClear();
	void TeamDetect();
	void TeamRefresh(bool Force);
	void TeamMarkDirty();
	int NumTeamPlayers() const { return (int)m_vTeamPlayers.size(); }
	const char *TeamPlayer(int Index) const { return m_vTeamPlayers[Index].c_str(); }
	const char *TeamStatusText() const { return m_aTeamStatus; }
	bool TeamReady() const { return m_TeamReady; }
	int NumCommonMaps() const { return (int)m_vCommonMaps.size(); }
	const SMapEntry &CommonMap(int Index) const { return m_vCommonMaps[Index]; }

	void OnUpdate() override;

private:
	enum class EStage
	{
		IDLE,
		DDNET,
		COOKIE,
		CSRF,
		API,
	};

	enum class EParseResult
	{
		OK,
		NOT_FOUND,
		ERROR,
	};

	struct SJob
	{
		std::string m_Name;
		ESource m_Source = ESource::DDNET;
		bool m_Individual = true;
		bool m_Force = false;
	};

	struct SCacheEntry
	{
		SProfile m_Profile;
		EStatus m_Status = EStatus::IDLE;
	};

	static std::string CacheKey(ESource Source, const char *pName);
	const SCacheEntry *FindCache(ESource Source, const char *pName) const;
	bool IsQueued(ESource Source, const char *pName) const;

	void Enqueue(const std::string &Name, ESource Source, bool Individual, bool Force);
	void PumpJobs();
	void StartJob(const SJob &Job);
	void StartDdnetRequest();
	void StartCookieRequest();
	void StartCsrfRequest();
	void StartApiRequest();
	void HandleDone();
	EParseResult ParseDdnet(const char *pData, size_t DataSize, SProfile *pOut) const;
	EParseResult ParseKog(const char *pData, size_t DataSize, SProfile *pOut) const;
	void CompleteJob(EStatus Status, const SProfile *pProfile);
	void FailJob();
	void UpdateStatusText();
	void UpdateTeamState();
	void ComputeTeamCommon();

	std::shared_ptr<IHttpRequest> m_pRequest;
	EStage m_Stage = EStage::IDLE;
	bool m_bRetried = false;
	SJob m_Job;
	bool m_HasJob = false;
	std::deque<SJob> m_qJobs;
	std::map<std::string, SCacheEntry> m_mCache;

	char m_aCookie[512] = "";
	char m_aNonce[128] = "";
	char m_aQuery[64] = "";
	char m_aStatusText[192] = "";
	EStatus m_Status = EStatus::IDLE;
	SProfile m_Profile;

	std::vector<std::string> m_vTeamPlayers;
	std::vector<SMapEntry> m_vCommonMaps;
	char m_aTeamStatus[192] = "";
	bool m_TeamReady = false;
	bool m_bTeamDirty = false;
	bool m_StartupAttempted = false;
};

#endif
