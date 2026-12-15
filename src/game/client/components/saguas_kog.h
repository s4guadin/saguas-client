#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_KOG_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_KOG_H

#include <base/types.h>

#include <game/client/component.h>

#include <memory>

class IHttpRequest;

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

	struct STeammate
	{
		char m_aName[64] = "";
		int m_Finishes = 0;
	};

	struct SDifficulty
	{
		int m_Finished = 0;
		int m_Total = 0;
	};

	CSaguasKog() = default;
	~CSaguasKog() override;
	int Sizeof() const override { return sizeof(*this); }

	CSaguasKog(const CSaguasKog &) = delete;
	CSaguasKog &operator=(const CSaguasKog &) = delete;

	bool Search(const char *pPlayer);

	EStatus Status() const { return m_Status; }
	const char *StatusText() const { return m_aStatusText; }
	const char *Query() const { return m_aQuery; }
	const char *Name() const { return m_aName; }
	int Rank() const { return m_Rank; }
	int Points() const { return m_Points; }
	int FixedPoints() const { return m_FixedPoints; }
	int SeasonPoints() const { return m_SeasonPoints; }
	const SDifficulty &Difficulty(int Index) const { return m_aDifficulties[Index]; }
	int NumTeammates() const { return m_NumTeammates; }
	const STeammate &Teammate(int Index) const { return m_aTeammates[Index]; }

	void OnUpdate() override;

private:
	enum class EStage
	{
		IDLE,
		COOKIE,
		CSRF,
		API,
	};

	void StartCookieRequest();
	void StartCsrfRequest();
	void StartApiRequest();
	void UpdateStatusText();
	void ResetResult();
	bool ParseApi(const char *pData, size_t DataSize);

	std::shared_ptr<IHttpRequest> m_pRequest;
	EStage m_Stage = EStage::IDLE;
	char m_aCookie[512] = "";
	char m_aNonce[128] = "";
	char m_aQuery[64] = "";
	char m_aName[64] = "";
	int m_Rank = 0;
	int m_Points = 0;
	int m_FixedPoints = 0;
	int m_SeasonPoints = 0;
	SDifficulty m_aDifficulties[7];
	STeammate m_aTeammates[10];
	int m_NumTeammates = 0;
	EStatus m_Status = EStatus::IDLE;
	char m_aStatusText[192] = "";
	bool m_StartupAttempted = false;
	bool m_bRetried = false;
};

#endif
