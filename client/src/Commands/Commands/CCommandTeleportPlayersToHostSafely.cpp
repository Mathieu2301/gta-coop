#include "stdafx.h"
#include "CCommandTeleportPlayersToHostSafely.h"
#include "CAreaConsistency.h"
#include <CGeneral.h>
#include <CPedPlacement.h>

static constexpr int MAX_TELEPORT_SLOTS = 3;
static constexpr float MIN_DIST = 1.0f;
static constexpr float MAX_DIST = 5.0f;
static void CalculateSafePositions(CVector& targetPos, float targetHeading, int playerCount, CVector* out) 
{
	assert(playerCount <= MAX_TELEPORT_SLOTS);
	
	if (playerCount == 0) return;

	for (int attempt = 0, pedIndex = 0; attempt < 2 && pedIndex < playerCount; attempt++)
	{
		for (float dist = MIN_DIST; dist <= MAX_DIST && pedIndex < playerCount; dist += 0.5f)
		{
			for (float angle = targetHeading + 2.35619f; angle < targetHeading + 6.28319f && pedIndex < playerCount; angle += attempt == 0 ? 0.7f : 0.35f)
			{
				float rad = CGeneral::LimitRadianAngle(angle);
				CVector offset(-sinf(rad), cosf(rad), 0.0f);
				CVector teleportPos = targetPos + offset * dist;

				if (CPedPlacement::FindZCoorForPed(&teleportPos))
				{
					if (!CWorld::TestSphereAgainstWorld(teleportPos, 0.35f, false, true, true, true, true, true, false)
						&& CWorld::GetIsLineOfSightClear(targetPos, teleportPos, true, true, false, true, true, false, false))
					{
						out[pedIndex++] = teleportPos;
					}
				}
			}
		}
	}
}

static void TeleportToHost(CNetworkPlayer** networkPlayers, int playerCount);

void CCommandTeleportPlayersToHostSafely::Process(CRunningScript* script)
{
	script->CollectParameters(3);

	assert(CLocalPlayer::m_bIsHost);

	int playerCount = 0;
	CNetworkPlayer* networkPlayers[MAX_TELEPORT_SLOTS];
	for (int i = 0; i < MAX_TELEPORT_SLOTS; i++)
	{
		if (ScriptParams[i] != -1)
		{
			if (auto ped = CPools::GetPed(ScriptParams[i]))
			{
				if (auto networkPlayer = CNetworkPlayerManager::GetPlayer(ped))
				{
					networkPlayers[playerCount] = networkPlayer;
					playerCount++;
				}
			}
		}
	}

	TeleportToHost(networkPlayers, playerCount);
}

static bool bFarPartnersTeleportPending = false;
static uint32_t nFarPartnersRequestedAt = 0;
static uint32_t nLastFarPartnersTeleport = 0;

void CCommandTeleportPlayersToHostSafely::RequestFarPartnersTeleport()
{
	bFarPartnersTeleportPending = true;
	nFarPartnersRequestedAt = GetTickCount();
}

// a partner the host has to bring: far away (an interior ~1000 m up is far from anyone outside)
static bool IsFarFromHost(CPlayerPed* host, CPed* ped)
{
	static constexpr float FAR_DISTANCE = 50.0f;
	return ped && ped->m_matrix && ped->m_fHealth > 0.0f &&
		(ped->GetPosition() - host->GetPosition()).Magnitude() > FAR_DISTANCE;
}

// area-aware move (the partner's own MoveLocalPlayer switches its visible area, like /bring)
static void BringPartner(CNetworkPlayer* networkPlayer, const CVector& position, uint8_t area)
{
	Packets::Blips::TeleportPlayerRequest packet{};
	packet.target = networkPlayer->m_playerId;
	packet.position = position;
	packet.area = area;
	GetPacketFactory().Send(packet);
}

void CCommandTeleportPlayersToHostSafely::ProcessPendingTeleport()
{
	if (!bFarPartnersTeleportPending || !CLocalPlayer::m_bIsHost)
		return;
	uint32_t now = GetTickCount();
	// a cutscene or a fade right after the script moved the host: wait for it (up to 15 s) instead of dropping it
	if (now - nFarPartnersRequestedAt > 15000)
	{
		bFarPartnersTeleportPending = false;
		return;
	}
	// one frame later, so the host position set by the script is applied
	if (now - nLastFarPartnersTeleport < 5000 || CCutsceneMgr::ms_running)
		return;
	CPlayerPed* host = FindPlayerPed(0);
	if (!host || !host->m_matrix)
		return;
	bFarPartnersTeleportPending = false;

	// real interiors sit ~1000 m up in their own area, a few are low. Other ground-level mission areas (the Atrium in
	// Just Business is area 18 at z 19) count as outside: CAreaConsistency keeps partners there in area 0, like /tp
	uint8_t area = CAreaConsistency::GetRealArea(host);
	if (host->GetPosition().z > 500.0f && area == 0)  // high up without an interior: flying, partners would end up in the sky
		return;

	CNetworkPlayer* partners[MAX_TELEPORT_SLOTS];
	int playerCount = 0;
	for (auto networkPlayer : CNetworkPlayerManager::m_pPlayers)
	{
		if (playerCount < MAX_TELEPORT_SLOTS && IsFarFromHost(host, networkPlayer->m_pPed))
			partners[playerCount++] = networkPlayer;
	}
	if (playerCount == 0)
		return;
	nLastFarPartnersTeleport = now;

	if (host->m_nPedFlags.bInVehicle && host->m_pVehicle)
	{
		// the host left in a mission vehicle (often full of story NPCs): put far partners beside it, so
		// CMissionPartnerVehicles counts them and spawns their copy of the vehicle right behind
		CVehicle* vehicle = host->m_pVehicle;
		CVector right = vehicle->m_matrix->right;
		for (int i = 0; i < playerCount; i++)
		{
			float side = (i % 2 == 0) ? 1.0f : -1.0f;
			CVector spot = vehicle->GetPosition() + right * (side * (3.5f + 1.5f * (i / 2)));
			BringPartner(partners[i], spot, area);
		}
		return;
	}

	if (area != 0)
	{
		for (int i = 0; i < playerCount; i++)
			BringPartner(partners[i], host->GetPosition(), area);
		return;
	}

	CVector positions[MAX_TELEPORT_SLOTS];
	for (int i = 0; i < playerCount; i++)
		positions[i] = CVector(0.0f, 0.0f, 0.0f);
	CalculateSafePositions(FindPlayerCoors(0), host->m_fCurrentRotation, playerCount, positions);
	for (int i = 0; i < playerCount; i++)
	{
		bool none = positions[i].x == 0.0f && positions[i].y == 0.0f && positions[i].z == 0.0f;
		// area 0 too: a partner who is inside somewhere has to switch back to the outside world
		BringPartner(partners[i], none ? host->GetPosition() : positions[i], 0);
	}
}

static void TeleportToHost(CNetworkPlayer** networkPlayers, int playerCount)
{
	if (playerCount == 0) return;

	CVector positions[MAX_TELEPORT_SLOTS];
	for (int i = 0; i < playerCount; i++)
		positions[i] = CVector(0.0f, 0.0f, 0.0f);

	CalculateSafePositions(FindPlayerCoors(0), FindPlayerPed(0)->m_fCurrentRotation, playerCount, positions);
	for (int i = 0; i < playerCount; i++)
	{
		if (positions[i].x == 0.0f && positions[i].y == 0.0f && positions[i].z == 0.0f)
		{
			positions[i] = FindPlayerCoors(0);
		}
		Packets::Scripts::TeleportPlayerScripted packet{};
		packet.playerid = networkPlayers[i]->m_playerId;
		packet.pos = positions[i];
		packet.heading = FindPlayerPed(0)->m_fCurrentRotation;
		GetPacketFactory().Send(packet);
	}
}
