#include "stdafx.h"
#include "CEntryExitMarkerSync.h"
#include "CEntryExitManager.h"

void CEntryExitMarkerSync::Send()
{
    Packets::Scripts::EnExSync packet{};
    packet.bDisabled = CEntryExitManager::ms_bDisabled;
    packet.bBurglary = CEntryExitManager::ms_bBurglaryHousesEnabled;
    packet.count = 0;

    for (auto pEntryExit : CEntryExitManager::mp_poolEntryExits)
    {
        packet.enexes[packet.count].areaId = pEntryExit->m_nArea;
        packet.enexes[packet.count].flags = pEntryExit->m_nFlags;
        packet.enexes[packet.count].rectLeft = static_cast<int16_t>(std::floor(pEntryExit->m_recEntrance.left));
        packet.enexes[packet.count].rectBottom = static_cast<int16_t>(std::floor(pEntryExit->m_recEntrance.bottom));

        packet.count++;
    }

    GetPacketFactory().Send(packet);

#ifdef PACKET_DEBUG_MESSAGES
    CChat::AddMessage("CEntryExitMarkerSync::Send %d %d %d", CEntryExitManager::ms_bDisabled,
        CEntryExitManager::ms_bBurglaryHousesEnabled, packet.count);
#endif
}

void CEntryExitMarkerSync::Receive(const Packets::Scripts::EnExSync& packet)
{
#ifdef PACKET_DEBUG_MESSAGES
    CChat::AddMessage("CEntryExitMarkerSync::Receive %d %d %d", CEntryExitManager::ms_bDisabled,
        CEntryExitManager::ms_bBurglaryHousesEnabled, packet.count);
#endif

    ms_lastData = packet;
    CEntryExitManager::ms_bDisabled = packet.bDisabled;
    CEntryExitManager::ms_bBurglaryHousesEnabled = packet.bBurglary;
    for (size_t i = 0; i < packet.count; i++)
    {
        for (auto pEntryExit : CEntryExitManager::mp_poolEntryExits)
        {
            if (static_cast<int16_t>(std::floor(pEntryExit->m_recEntrance.left)) == packet.enexes[i].rectLeft &&
                static_cast<int16_t>(std::floor(pEntryExit->m_recEntrance.bottom)) == packet.enexes[i].rectBottom &&
                pEntryExit->m_nArea == packet.enexes[i].areaId)
            {
                pEntryExit->m_nFlags = packet.enexes[i].flags;
            }
        }
    }
}

// Some saves carry CJ's house and the first shops locked although their missions are passed: they were written by a
// partner whose own new game had locked them. No script opens them again, so the host does, from the story counters.
// The game locks these doors only before those missions are passed. Entrances and exits share the name: both get opened.
void CEntryExitMarkerSync::ReopenUnlockedDoors()
{
    constexpr int FLAG_INTRO_MISSION_COUNTER = 448;     // $flag_intro_mission_counter, 2 once Ryder is passed
    constexpr int ADDED_ALL_CLOTHES_BLIPS = 2656;       // $added_all_clothes_blips_before, 1 once Nines and AK's is passed
    static uint32_t lastCheck = 0;

    if (!CLocalPlayer::m_bIsHost || !FindPlayerPed(0) || CTimer::m_snTimeInMilliseconds < 3000 ||
        GetTickCount() - lastCheck < 2000)
        return;
    lastCheck = GetTickCount();

    const int* globals = reinterpret_cast<const int*>(&CTheScripts::ScriptSpace[0]);
    const bool ryder = globals[FLAG_INTRO_MISSION_COUNTER] >= 2;
    const bool clothes = globals[ADDED_ALL_CLOTHES_BLIPS] == 1;
    if (!ryder && !clothes)
        return;

    for (auto pEntryExit : CEntryExitManager::mp_poolEntryExits)
    {
        if (pEntryExit->m_nFlags.bEnableAccess)
            continue;

        auto named = [&](const char* name) { return strncmp(pEntryExit->m_szName, name, 8) == 0; };
        if ((ryder && (named("CARLS") || named("BARBERS") || named("BARBER2") || named("BARBER3") || named("TATTOO"))) ||
            (clothes && (named("CSCHP") || named("CSSPRT") || named("LACS1"))))
        {
            pEntryExit->m_nFlags.bEnableAccess = true;
            ms_bUpdateAfterProcessingThisFrame = true;  // the partner gets the new door states
        }
    }
}

// A quick-play client joins from the menu and only then starts its own new game: the host's door states (sent when the
// client connects) land before the game loads its entries/exits, and the new game resets them, so story doors the host
// already unlocked (CJ's house, CARLS) stayed locked for the partner. Apply the host's last states again once the
// partner's game is running, and after every new game or load (the game clock starts over).
void CEntryExitMarkerSync::Process()
{
    ReopenUnlockedDoors();

    static bool applied = false;
    static uint32_t lastGameTime = 0;

    uint32_t gameTime = CTimer::m_snTimeInMilliseconds;
    if (gameTime < lastGameTime)
        applied = false;
    lastGameTime = gameTime;

    if (applied || CLocalPlayer::m_bIsHost || ms_lastData.count == 0 || !FindPlayerPed(0) || gameTime < 3000)
        return;

    applied = true;
    Receive(ms_lastData);
}
