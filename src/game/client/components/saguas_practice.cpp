#include "saguas_practice.h"

#include <base/log.h>

#include <engine/console.h>
#include <engine/shared/config.h>

#include <game/client/gameclient.h>
#include <game/client/prediction/entities/character.h>
#include <game/localization.h>

void CSaguasPractice::OnConsoleInit()
{
	Console()->Register("sg_practice", "", CFGFLAG_CLIENT, ConToggle, this, "Toggle fast practice: play a local copy of the world");
	Console()->Register("sg_practice_stop", "", CFGFLAG_CLIENT, ConStop, this, "Leave fast practice and go back to the server");
	Console()->Register("sg_practice_rebuild", "", CFGFLAG_CLIENT, ConRebuild, this, "Rebuild the local practice world from the server state");
}

void CSaguasPractice::ConToggle(IConsole::IResult *pResult, void *pUserData)
{
	((CSaguasPractice *)pUserData)->Toggle();
}

void CSaguasPractice::ConStop(IConsole::IResult *pResult, void *pUserData)
{
	CSaguasPractice *pThis = (CSaguasPractice *)pUserData;
	if(pThis->IsActive())
		pThis->Stop(Localize("Fast practice off"));
}

void CSaguasPractice::ConRebuild(IConsole::IResult *pResult, void *pUserData)
{
	((CSaguasPractice *)pUserData)->Rebuild();
}

void CSaguasPractice::OnStateChange(int NewState, int OldState)
{
	if(NewState != IClient::STATE_ONLINE)
		Stop(nullptr);
}

void CSaguasPractice::OnMapLoad()
{
	Stop(nullptr);
}

void CSaguasPractice::Print(const char *pMessage)
{
	if(pMessage == nullptr)
		return;
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "[saguas] %s", pMessage);
	GameClient()->Echo(aBuf);
	log_info("saguas-practice", "%s", pMessage);
}

void CSaguasPractice::Toggle()
{
	if(m_Active)
		Stop(Localize("Fast practice off"));
	else
		Start();
}

// Cuts the ties CopyWorld made with the world we copied from, so that what
// happens in here never reaches the world the server fills.
void CSaguasPractice::Detach()
{
	for(int Type = 0; Type < CGameWorld::NUM_ENTTYPES; Type++)
	{
		for(CEntity *pEnt = m_World.FindFirst(Type); pEnt; pEnt = pEnt->TypeNext())
		{
			if(pEnt->m_pParent != nullptr)
			{
				if(pEnt->m_pParent->m_pChild == pEnt)
					pEnt->m_pParent->m_pChild = nullptr;
				pEnt->m_pParent = nullptr;
			}
		}
	}
	if(m_World.m_pParent != nullptr)
	{
		if(m_World.m_pParent->m_pChild == &m_World)
			m_World.m_pParent->m_pChild = nullptr;
		m_World.m_pParent = nullptr;
	}
	m_World.m_IsValidCopy = true;
}

void CSaguasPractice::Start()
{
	if(m_Active)
		return;

	if(Client()->State() != IClient::STATE_ONLINE)
	{
		Print(Localize("Connect to a server before using fast practice"));
		return;
	}
	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	if(LocalId < 0 || GameClient()->m_Snap.m_SpecInfo.m_Active || !GameClient()->m_Snap.m_aCharacters[LocalId].m_Active)
	{
		Print(Localize("Your tee has to be alive and playing to start fast practice"));
		return;
	}
	if(GameClient()->m_GameWorld.GetCharacterById(LocalId) == nullptr)
	{
		Print(Localize("Waiting for the next snapshot; try fast practice again in a moment"));
		return;
	}

	m_ClientId = LocalId;
	if(!BuildWorld())
	{
		m_ClientId = -1;
		Print(Localize("Could not copy your tee; try fast practice again in a moment"));
		return;
	}

	for(int &Tick : m_aInputTicks)
		Tick = -1;
	const CNetObj_PlayerInput *pCurrent = (const CNetObj_PlayerInput *)Client()->GetInput(Client()->PredGameTick(g_Config.m_ClDummy), 0);
	m_Fire = pCurrent != nullptr ? pCurrent->m_Fire : 0;
	m_Active = true;
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), Localize("Fast practice on with %d tees in the local world"), NumTees());
	Print(aBuf);
}

// Copies the server state into the local world. With copy world on, the other
// tees come along: they stand where they were and you can hook and hammer
// them, while on the server nothing of this happens.
int CSaguasPractice::NumTees()
{
	int Num = 0;
	for(int i = 0; i < MAX_CLIENTS; i++)
		if(m_World.GetCharacterById(i) != nullptr)
			Num++;
	return Num;
}

bool CSaguasPractice::BuildWorld()
{
	if(m_ClientId < 0)
		return false;

	m_World.CopyWorld(&GameClient()->m_GameWorld);
	Detach();

	if(g_Config.m_SgPracticeCopyPlayers == 0)
	{
		for(int i = 0; i < MAX_CLIENTS; i++)
		{
			if(i == m_ClientId)
				continue;
			if(CCharacter *pChar = m_World.GetCharacterById(i))
				pChar->Destroy();
		}
	}

	if(m_World.GetCharacterById(m_ClientId) == nullptr)
		return false;

	m_AnchorTick = m_World.GameTick();
	return true;
}

void CSaguasPractice::Rebuild()
{
	if(!m_Active)
	{
		Start();
		return;
	}
	if(GameClient()->m_GameWorld.GetCharacterById(m_ClientId) == nullptr)
	{
		Print(Localize("Waiting for the next snapshot; try fast practice again in a moment"));
		return;
	}
	if(!BuildWorld())
	{
		Stop(Localize("Fast practice stopped: your tee is gone from the local world"));
		return;
	}
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), Localize("Local world rebuilt with %d tees"), NumTees());
	Print(aBuf);
}

void CSaguasPractice::Stop(const char *pReason)
{
	if(!m_Active)
		return;
	m_Active = false;
	m_AnchorTick = -1;
	m_ClientId = -1;
	Print(pReason);
}

void CSaguasPractice::OnOutgoingInput(int *pData, int Tick)
{
	if(!m_Active || pData == nullptr)
		return;

	CNetObj_PlayerInput *pInput = (CNetObj_PlayerInput *)pData;
	const int Index = ((Tick % NUM_INPUTS) + NUM_INPUTS) % NUM_INPUTS;
	m_aInputs[Index] = *pInput;
	m_aInputTicks[Index] = Tick;

	// What the server gets: you standing still, still looking around.
	pInput->m_Direction = 0;
	pInput->m_Jump = 0;
	pInput->m_Hook = 0;
	pInput->m_Fire = m_Fire;
	pInput->m_WantedWeapon = 0;
	pInput->m_NextWeapon = 0;
	pInput->m_PrevWeapon = 0;
}

const CNetObj_PlayerInput *CSaguasPractice::InputForTick(int Tick) const
{
	// The newest input at or before this tick, as the engine does it.
	int Best = -1;
	for(int i = 0; i < NUM_INPUTS; i++)
	{
		if(m_aInputTicks[i] != -1 && m_aInputTicks[i] <= Tick && (Best == -1 || m_aInputTicks[Best] < m_aInputTicks[i]))
			Best = i;
	}
	return Best != -1 ? &m_aInputs[Best] : nullptr;
}

// The commands you can use inside the local world. They change nothing on
// the server, and an unknown command is sent on as a normal chat message.
bool CSaguasPractice::OnChatCommand(const char *pLine)
{
	if(!m_Active || pLine == nullptr || pLine[0] != '/')
		return false;

	char aCommand[32];
	const char *pArgs = pLine + 1;
	int Len = 0;
	while(pArgs[Len] != '\0' && pArgs[Len] != ' ' && Len < (int)sizeof(aCommand) - 1)
	{
		aCommand[Len] = pArgs[Len];
		Len++;
	}
	aCommand[Len] = '\0';
	pArgs = pArgs[Len] == ' ' ? pArgs + Len + 1 : pArgs + Len;

	CCharacter *pChar = m_World.GetCharacterById(m_ClientId);
	if(pChar == nullptr)
		return false;

	CCharacterCore Core = pChar->GetCore();
	bool Changed = false;
	char aBuf[128];

	const auto Weapon = [&](int Id, const char *pName) {
		pChar->GiveWeapon(Id);
		pChar->SetWeapon(Id);
		str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Weapon"), pName);
		Print(aBuf);
	};

	if(str_comp_nocase(aCommand, "freeze") == 0)
	{
		const int Seconds = pArgs[0] != '\0' ? str_toint(pArgs) : 0;
		if(Seconds > 0)
			pChar->Freeze(Seconds);
		else
			pChar->Freeze();
		Print(Localize("Frozen"));
	}
	else if(str_comp_nocase(aCommand, "unfreeze") == 0)
	{
		pChar->Unfreeze();
		Print(Localize("Unfrozen"));
	}
	else if(str_comp_nocase(aCommand, "hammer") == 0)
		Weapon(WEAPON_HAMMER, "hammer");
	else if(str_comp_nocase(aCommand, "gun") == 0)
		Weapon(WEAPON_GUN, "gun");
	else if(str_comp_nocase(aCommand, "shotgun") == 0)
		Weapon(WEAPON_SHOTGUN, "shotgun");
	else if(str_comp_nocase(aCommand, "grenade") == 0)
		Weapon(WEAPON_GRENADE, "grenade");
	else if(str_comp_nocase(aCommand, "laser") == 0 || str_comp_nocase(aCommand, "rifle") == 0)
		Weapon(WEAPON_LASER, "laser");
	else if(str_comp_nocase(aCommand, "weapons") == 0)
	{
		pChar->GiveAllWeapons();
		Print(Localize("All weapons"));
	}
	else if(str_comp_nocase(aCommand, "ninja") == 0)
	{
		pChar->GiveNinja();
		Print(Localize("Ninja"));
	}
	else if(str_comp_nocase(aCommand, "unninja") == 0)
	{
		pChar->RemoveNinja();
		Print(Localize("No ninja"));
	}
	else if(str_comp_nocase(aCommand, "jetpack") == 0 || str_comp_nocase(aCommand, "unjetpack") == 0)
	{
		Core.m_Jetpack = aCommand[0] != 'u' && aCommand[0] != 'U';
		Changed = true;
		Print(Core.m_Jetpack ? Localize("Jetpack on") : Localize("Jetpack off"));
	}
	else if(str_comp_nocase(aCommand, "infjump") == 0 || str_comp_nocase(aCommand, "uninfjump") == 0)
	{
		Core.m_EndlessJump = aCommand[0] != 'u' && aCommand[0] != 'U';
		Changed = true;
		Print(Core.m_EndlessJump ? Localize("Endless jump on") : Localize("Endless jump off"));
	}
	else if(str_comp_nocase(aCommand, "invincible") == 0 || str_comp_nocase(aCommand, "uninvincible") == 0)
	{
		const bool On = aCommand[0] != 'u' && aCommand[0] != 'U';
		pChar->SetSuper(On);
		Print(On ? Localize("Invincible on") : Localize("Invincible off"));
	}
	else if(str_comp_nocase(aCommand, "solo") == 0 || str_comp_nocase(aCommand, "unsolo") == 0)
	{
		const bool On = aCommand[0] != 'u' && aCommand[0] != 'U';
		pChar->SetSolo(On);
		Print(On ? Localize("Solo on") : Localize("Solo off"));
	}
	else if(str_comp_nocase(aCommand, "tc") == 0 || str_comp_nocase(aCommand, "telecursor") == 0 || str_comp_nocase(aCommand, "tp") == 0)
	{
		Core.m_Pos = GameClient()->m_Controls.m_aTargetPos[g_Config.m_ClDummy];
		Core.m_Vel = vec2(0.0f, 0.0f);
		Core.m_HookState = HOOK_IDLE;
		Changed = true;
		Print(Localize("Moved to the cursor"));
	}
	else if(str_comp_nocase(aCommand, "rebuild") == 0)
	{
		Rebuild();
	}
	else if(str_comp_nocase(aCommand, "practice") == 0 || str_comp_nocase(aCommand, "ajuda") == 0)
	{
		Print(Localize("Practice commands: /freeze /unfreeze /hammer /gun /shotgun /grenade /laser /weapons /ninja /jetpack /infjump /invincible /solo /tc /rebuild"));
	}
	else
	{
		return false; // not ours: the server gets it
	}

	if(Changed)
		pChar->SetCore(Core);
	return true;
}

void CSaguasPractice::Advance()
{
	if(!m_Active)
		return;

	const int Target = Client()->GameTick(g_Config.m_ClDummy);
	if(m_AnchorTick < 0 || Target - m_AnchorTick > SERVER_TICK_SPEED)
	{
		// Way behind, after a lag spike: start again from here.
		m_AnchorTick = Target;
		m_World.m_GameTick = Target;
		return;
	}

	while(m_AnchorTick < Target)
	{
		CCharacter *pChar = m_World.GetCharacterById(m_ClientId);
		if(pChar == nullptr)
		{
			Stop(Localize("Fast practice stopped: your tee is gone from the local world"));
			return;
		}

		const int Tick = m_AnchorTick + 1;
		const CNetObj_PlayerInput *pInput = InputForTick(Tick);
		if(pInput != nullptr)
			pChar->OnDirectInput(pInput);
		m_World.m_GameTick = Tick;
		if(pInput != nullptr)
			pChar->OnPredictedInput(pInput);
		m_World.Tick();
		m_AnchorTick = Tick;
	}
}
