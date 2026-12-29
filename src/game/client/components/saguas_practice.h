#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_PRACTICE_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_PRACTICE_H

#include <engine/console.h>

#include <game/client/component.h>
#include <game/client/prediction/gameworld.h>

/* Fast practice: keeps a local copy of the world and plays it with your input
 * instead of the server's. Nothing you do here reaches the server, and your
 * tee stays where it was, so turning it off puts you back in the run.
 *
 * The local world is the one the prediction already simulates; practice only
 * stops it from being reset to the server state on every tick. */
class CSaguasPractice : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }

	void OnConsoleInit() override;
	void OnStateChange(int NewState, int OldState) override;
	void OnMapLoad() override;

	bool IsActive() const { return m_Active; }
	CGameWorld *World() { return &m_World; }

	void Toggle();
	void Start();
	void Stop(const char *pReason);
	// Takes a fresh copy of the server state without leaving practice.
	void Rebuild();

	// The input you really made, used by the local world. The one sent to the
	// server is emptied, so the tee there does not move.
	void OnOutgoingInput(int *pData, int Tick);
	const CNetObj_PlayerInput *InputForTick(int Tick) const;

	// Brings the local world up to the current tick. Called before predicting.
	void Advance();

	// A practice command typed in the chat. Returns true when it was handled
	// here, so that it is never sent to the server.
	bool OnChatCommand(const char *pLine);

private:
	static void ConToggle(IConsole::IResult *pResult, void *pUserData);
	static void ConStop(IConsole::IResult *pResult, void *pUserData);
	static void ConRebuild(IConsole::IResult *pResult, void *pUserData);
	bool BuildWorld();
	int NumTees();
	void Detach();
	void Print(const char *pMessage);

	enum
	{
		NUM_INPUTS = 200,
	};

	bool m_Active = false;
	int m_AnchorTick = -1;
	int m_ClientId = -1;
	int m_Fire = 0;
	CGameWorld m_World;
	CNetObj_PlayerInput m_aInputs[NUM_INPUTS];
	int m_aInputTicks[NUM_INPUTS] = {0};
};

#endif
