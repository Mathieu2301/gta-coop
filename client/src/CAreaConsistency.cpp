#include "stdafx.h"
#include "CAreaConsistency.h"
#include "CAutoTest.h"

// Interiors with a real door that do not sit ~1000 m up (every entry/exit of data/maps with an area and a low exit),
// with some margin around their pieces. The Atrium (18, z 19) is left out on purpose: missions treat it as outside.
struct SLowInterior
{
    uint8_t area;
    CVector min, max;
};
static const SLowInterior LOW_INTERIORS[] = {
    {10, {405.0f, 2525.0f, 0.0f}, {430.0f, 2552.0f, 13.5f}},        // Verdant Meadows, under the airfield (DESHOUS)
    {17, {-1000.0f, 1800.0f, 0.0f}, {-900.0f, 2000.0f, 45.0f}},     // Sherman Dam (DAMIN, DAMOUT)
    {18, {-260.0f, 1370.0f, 20.0f}, {-190.0f, 1435.0f, 45.0f}},     // Lil' Probe Inn (UFOBAR)
    {1, {650.0f, -490.0f, -40.0f}, {715.0f, -420.0f, -10.0f}},      // truck stop diner (TSDINER)
};

uint8_t CAreaConsistency::GetRealArea(CPed* ped)
{
    const CVector pos = ped->GetPosition();
    if (pos.z > 500.0f)
        return ped->m_nAreaCode;
    for (const SLowInterior& room : LOW_INTERIORS)
        if (ped->m_nAreaCode == room.area && pos.x > room.min.x && pos.x < room.max.x && pos.y > room.min.y &&
            pos.y < room.max.y && pos.z > room.min.z && pos.z < room.max.z)
            return room.area;
    return 0;
}

void CAreaConsistency::Process()
{
    static uint32_t mismatchSince = 0;

    CPlayerPed* player = FindPlayerPed(0);
    // scenes, fades and cutscenes switch the area on purpose (and players are hidden then)
    if (!player || !player->m_matrix || CCutsceneMgr::ms_running || TheCamera.m_bWideScreenOn ||
        TheCamera.m_fFadeAlpha > 0.0f || CPad::GetPad(0)->DisablePlayerControls)
    {
        mismatchSince = 0;
        return;
    }

    // interiors sit ~1000 m up in their own area, except a few low ones
    bool outside = player->GetPosition().z < 500.0f;
    int wanted = GetRealArea(player);
    if (CGame::currArea == wanted && player->m_nAreaCode == wanted)
    {
        mismatchSince = 0;
        return;
    }
    if (!outside && wanted == 0)  // inside but the ped's own area is unknown: nothing safe to do
        return;

    // a script can switch the area a moment before it moves the player: act only on a lasting mismatch
    uint32_t now = CTimer::m_snTimeInMilliseconds;
    if (mismatchSince == 0)
    {
        mismatchSince = now;
        return;
    }
    if (now - mismatchSince < 1500)
        return;
    mismatchSince = 0;

    CAutoTest::Event("area_corrected", "\"from\":" + std::to_string(CGame::currArea) + ",\"to\":" + std::to_string(wanted));
    Command<Commands::SET_AREA_VISIBLE>(wanted);
    Command<Commands::SET_CHAR_AREA_VISIBLE>(CPools::GetPedRef(player), wanted);
}
