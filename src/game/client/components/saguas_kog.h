#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_KOG_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_KOG_H

#include <base/types.h>

#include <game/client/component.h>

#include <memory>
#include <string>

class IHttpRequest;

/* Saguas player stats: KoG profiles through the public kog.tw JSON API. */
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

	struct SCategory
	{
		char m_aName[32] = "";
		int m_Points = 0;
		int m_Total = 0;
	};

	struct SFinish
	{
		char m_aMap[64] = "";
		float m_Time = 0.0f;
		int m_Count = 0;
	};

	struct STeammate
	{
		char m_aName[64] = "";
		int m_Finishes = 0;
	};

	struct SProfile
	{
		bool m_Valid = false;
		char m_aName[64] = "";
		int m_Rank = 0;
		int m_Points = 0;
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
	};

	// The stats tab remembers the last search and repeats it on startup.
	explicit CSaguasKog(bool RememberSearch = true) :
		m_RememberSearch(RememberSearch) {}
	~CSaguasKog() override;
	int Sizeof() const override { return sizeof(*this); }

	CSaguasKog(const CSaguasKog &) = delete;
	CSaguasKog &operator=(const CSaguasKog &) = delete;

	bool Search(const char *pPlayer);
	bool Refresh();

	EStatus Status() const { return m_Status; }
	const char *StatusText() const { return m_aStatusText; }
	const char *Query() const { return m_aQuery; }
	const SProfile &Profile() const { return m_Profile; }

	void OnUpdate() override;

private:
	enum class EStage
	{
		IDLE,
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

	void StartJob();
	void StartCookieRequest();
	void StartCsrfRequest();
	void StartApiRequest();
	void HandleDone();
	EParseResult ParseKog(const char *pData, size_t DataSize, SProfile *pOut) const;
	void CompleteJob(EStatus Status, const SProfile *pProfile);
	void FailJob();
	void UpdateStatusText();

	std::shared_ptr<IHttpRequest> m_pRequest;
	EStage m_Stage = EStage::IDLE;
	bool m_bRetried = false;
	std::string m_JobName;

	char m_aCookie[512] = "";
	char m_aNonce[128] = "";
	char m_aQuery[64] = "";
	char m_aStatusText[192] = "";
	EStatus m_Status = EStatus::IDLE;
	SProfile m_Profile;
	bool m_RememberSearch;
	bool m_StartupAttempted = false;
};

#endif
