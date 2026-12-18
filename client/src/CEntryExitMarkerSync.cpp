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

// A quick-play client joins from the menu and only then starts its own new game: the host's door states (sent when the
// client connects) land before the game loads its entries/exits, and the new game resets them, so story doors the host
// already unlocked (CJ's house, CARLS) stayed locked for the partner. Apply the host's last states again once the
// partner's game is running, and after every new game or load (the game clock starts over).
void CEntryExitMarkerSync::Process()
{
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
