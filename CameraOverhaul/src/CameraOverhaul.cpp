// Camera Overhaul - GTA V (Script Hook V)
//
//  - Smoothing : two modes (change live in the F10 menu with Num7 / Num9)
//        1 Compatible : smooths by nudging the game camera. Works with everything,
//                       but the game treats it like a camera cut so motion blur drops while moving.
//        2 Cinematic  : renders a smoothed copy of the game camera. Very smooth, keeps motion blur.
//  - Sway      : slow sway using the game's own camera shake, on foot + in vehicles
//  - Bobbing   : 1st person, on foot only, one bump for every footstep
// Menu: F10. Numpad: 8/2 select, 4/6 intensity -/+5, -/+ (num) +/-1, 5 on/off,
//                    1/3 sway type, 7/9 smoothing mode, 0 save.

#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include "natives.h"
#include "main.h"

// ---------------------------------------------------------------- natives
namespace N {
    inline Ped    PlayerPed()           { return invoke<Ped>(0xD80958FC74E988A6ULL); }
    inline Player PlayerId()            { return invoke<Player>(0x4F8644AF03D0E0D6ULL); }
    inline float  FrameTime()           { return invoke<float>(0x15C40837039FFAF7ULL); }
    inline BOOL   PauseMenu()           { return invoke<BOOL>(0xB0034A223497FFCBULL); }
    inline BOOL   InVehicle(Ped p)      { return invoke<BOOL>(0x997ABD671D25CA0BULL, p, 0); }
    inline BOOL   Ragdoll(Ped p)        { return invoke<BOOL>(0x47E4E977581C5B55ULL, p); }
    inline BOOL   Falling(Ped p)        { return invoke<BOOL>(0xFB92A102F1C4DFA3ULL, p); }
    inline BOOL   FreeAiming(Player p)  { return invoke<BOOL>(0x2E397FD2ECD37C87ULL, p); }
    inline float  Speed(Entity e)       { return invoke<float>(0xD5037BA82E12416FULL, e); }
    inline float  CtrlNorm(int control) { return invoke<float>(0xEC3C9B8D5327B563ULL, 0, control); }

    inline BOOL    PlayerDead(Player p) { return PLAYER::IS_PLAYER_DEAD(p); }
    inline BOOL    Cutscene()           { return CUTSCENE::IS_CUTSCENE_ACTIVE(); }
    inline BOOL    SwitchActive()       { return STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS(); }
    inline Vehicle VehicleOf(Ped p)     { return PED::GET_VEHICLE_PED_IS_IN(p, FALSE); }
    inline Vector3 Coords(Entity e)     { return ENTITY::GET_ENTITY_COORDS(e, TRUE); }
    inline Vector3 Velocity(Entity e)   { return ENTITY::GET_ENTITY_VELOCITY(e); }
    inline Vector3 Bone(Ped p, int b)   { return PED::GET_PED_BONE_COORDS(p, b, 0.f, 0.f, 0.f); }

    inline BOOL  CamRendering()         { return CAM::IS_GAMEPLAY_CAM_RENDERING(); }
    inline Cam   RenderingCam()         { return CAM::GET_RENDERING_CAM(); }
    inline int   PedCamView()           { return CAM::GET_FOLLOW_PED_CAM_VIEW_MODE(); }
    inline int   VehCamView()           { return CAM::GET_FOLLOW_VEHICLE_CAM_VIEW_MODE(); }
    inline Vector3 CamPos()             { return CAM::GET_GAMEPLAY_CAM_COORD(); }
    inline Vector3 CamRot()             { return CAM::GET_GAMEPLAY_CAM_ROT(2); }
    inline float CamFov()               { return CAM::GET_GAMEPLAY_CAM_FOV(); }
    inline float RelHeading()           { return CAM::GET_GAMEPLAY_CAM_RELATIVE_HEADING(); }
    inline float RelPitch()             { return CAM::GET_GAMEPLAY_CAM_RELATIVE_PITCH(); }
    inline void  SetRelHeading(float h) { CAM::SET_GAMEPLAY_CAM_RELATIVE_HEADING(h); }
    inline void  SetRelPitch(float p)   { CAM::SET_GAMEPLAY_CAM_RELATIVE_PITCH(p, 1.0f); }
    inline void  ShakeStart(char* t, float a) { CAM::SHAKE_GAMEPLAY_CAM(t, a); }
    inline void  ShakeAmp(float a)      { CAM::SET_GAMEPLAY_CAM_SHAKE_AMPLITUDE(a); }
    inline void  ShakeStop()            { CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE); }
    inline BOOL  IsShaking()            { return CAM::IS_GAMEPLAY_CAM_SHAKING(); }

    inline void  DrawRect(float x, float y, float w, float h, int r, int g, int b, int a)
                                        { invoke<Void>(0x3A618A217E5154F0ULL, x, y, w, h, r, g, b, a); }
    inline void  Text(const char* s, float x, float y, float scale, int r, int g, int b, int a = 255) {
        invoke<Void>(0x66E0276CC5F6B9DAULL, 0);                  // font
        invoke<Void>(0x07C837F9A01C34C9ULL, 0.0f, scale);        // scale
        invoke<Void>(0xBE6B23FFA53FB442ULL, r, g, b, a);         // colour
        invoke<Void>(0x2513DFB0FB8400FEULL);                     // outline
        invoke<Void>(0x25FBB336DF1804CBULL, "STRING");           // begin text command
        invoke<Void>(0x6C188BE134E074AAULL, s);                  // add substring
        invoke<Void>(0xCD015E5BB0D96A57ULL, x, y, 0);            // end text command
    }
}

// ---------------------------------------------------------------- settings
enum { FX_SMOOTH = 0, FX_SWAY = 1, FX_BOB = 2, FX_COUNT = 3 };
struct Effect { bool on; int pct; };

static HMODULE g_module;
static char    g_iniPath[MAX_PATH];
static Effect  g_fx[FX_COUNT] = { {true, 40}, {true, 50}, {true, 50} };
static const char* kSection[FX_COUNT] = { "Smoothing", "Sway", "HeadBobbing" };
static const char* kName[FX_COUNT]    = { "Camera Smoothing", "Camera Sway", "Head Bobbing" };
static const char* kScope[FX_COUNT]   = { "1st+3rd, foot+vehicle", "1st+3rd, foot+vehicle", "1st person, every footstep" };

static const char* kShakeTypes[] = { "DRUNK_SHAKE", "FAMILY5_DRUG_TRIP_SHAKE",
                                     "ROAD_VIBRATION_SHAKE", "HAND_SHAKE" };
static const int kShakeCount = (int)(sizeof(kShakeTypes) / sizeof(kShakeTypes[0]));

static int   g_menuKey      = VK_F10;
static int   g_smoothMode   = 2;       // 1 = Compatible, 2 = Cinematic
static float g_maxLagSec    = 0.30f;   // smoothing time constant per stage at 100% (2 stages)
static int   g_fpSmooth     = 1;       // cinematic smoothing in first person (0 = off there)
static float g_nearClipFP   = 0.20f;   // cinematic camera near clip in first person (hides the head)
static float g_farClip      = 3000.f;
static float g_latency      = 1.0f;    // frames of camera lag compensated for moving vehicles / characters
static int   g_cineOwnSway  = 0;       // 1 = add our own sway to the cinematic camera
static float g_ownSwayYaw   = 2.20f, g_ownSwayPitch = 1.40f;
static int   g_smoothPitch  = 0;       // compatible mode only
static int   g_smoothSprint = 0;       // compatible mode only
static char  g_swayType[48] = "DRUNK_SHAKE";
static bool  g_swayTypeChanged = false;
static float g_swayMaxAmp   = 2.00f;
static float g_bobPitchDeg  = 0.70f;   // dip at every footstep at 100%
static float g_bobHeadDeg   = 1.00f;   // lean to the stepping foot at 100%

static bool  g_menu = false;
static int   g_sel  = 0;
static DWORD g_savedMsgUntil = 0;

static void LoadIni() {
    GetModuleFileNameA(g_module, g_iniPath, MAX_PATH);
    char* dot = strrchr(g_iniPath, '.');
    if (dot) strcpy_s(dot, g_iniPath + MAX_PATH - dot, ".ini");

    g_menuKey = GetPrivateProfileIntA("General", "MenuKeyVK", VK_F10, g_iniPath);
    for (int i = 0; i < FX_COUNT; ++i) {
        g_fx[i].on  = GetPrivateProfileIntA(kSection[i], "Enabled", g_fx[i].on, g_iniPath) != 0;
        g_fx[i].pct = std::clamp((int)GetPrivateProfileIntA(kSection[i], "Intensity", g_fx[i].pct, g_iniPath), 0, 100);
    }
    g_smoothMode = std::clamp((int)GetPrivateProfileIntA("Smoothing", "Mode", 2, g_iniPath), 1, 2);
    GetPrivateProfileStringA("Sway", "ShakeType", "DRUNK_SHAKE", g_swayType, 48, g_iniPath);
    bool known = false;
    for (int i = 0; i < kShakeCount; ++i) if (strcmp(g_swayType, kShakeTypes[i]) == 0) known = true;
    if (!known) strcpy_s(g_swayType, "DRUNK_SHAKE");

    auto f = [](const char* k, float d) {
        char buf[32], def[32]; sprintf_s(def, "%.4f", d);
        GetPrivateProfileStringA("Tuning", k, def, buf, 32, g_iniPath);
        return (float)atof(buf);
    };
    g_maxLagSec    = f("SmoothingMaxLagSeconds", g_maxLagSec);
    g_fpSmooth     = GetPrivateProfileIntA("Tuning", "FirstPersonSmoothing", 1, g_iniPath);
    g_nearClipFP   = f("CinematicNearClipFirstPerson", g_nearClipFP);
    g_farClip      = f("CinematicFarClip", g_farClip);
    g_latency      = f("CinematicLatencyFrames", g_latency);
    g_cineOwnSway  = GetPrivateProfileIntA("Tuning", "CinematicOwnSway", 0, g_iniPath);
    g_ownSwayYaw   = f("CinematicOwnSwayYawDegrees", g_ownSwayYaw);
    g_ownSwayPitch = f("CinematicOwnSwayPitchDegrees", g_ownSwayPitch);
    g_smoothPitch  = GetPrivateProfileIntA("Tuning", "SmoothPitch", 0, g_iniPath);
    g_smoothSprint = GetPrivateProfileIntA("Tuning", "SmoothWhileSprinting", 0, g_iniPath);
    g_swayMaxAmp   = f("SwayMaxAmplitude", g_swayMaxAmp);
    g_bobPitchDeg  = f("BobPitchDegrees", g_bobPitchDeg);
    g_bobHeadDeg   = f("BobHeadingDegrees", g_bobHeadDeg);
}

static void SaveIni() {
    char b[16];
    sprintf_s(b, "%d", g_menuKey);
    WritePrivateProfileStringA("General", "MenuKeyVK", b, g_iniPath);
    for (int i = 0; i < FX_COUNT; ++i) {
        WritePrivateProfileStringA(kSection[i], "Enabled", g_fx[i].on ? "1" : "0", g_iniPath);
        sprintf_s(b, "%d", g_fx[i].pct);
        WritePrivateProfileStringA(kSection[i], "Intensity", b, g_iniPath);
    }
    sprintf_s(b, "%d", g_smoothMode);
    WritePrivateProfileStringA("Smoothing", "Mode", b, g_iniPath);
    WritePrivateProfileStringA("Sway", "ShakeType", g_swayType, g_iniPath);
    g_savedMsgUntil = GetTickCount() + 2000;
}

static void CycleShakeType(int dir) {
    int idx = 0;
    for (int i = 0; i < kShakeCount; ++i) if (strcmp(g_swayType, kShakeTypes[i]) == 0) { idx = i; break; }
    idx = (idx + dir + kShakeCount) % kShakeCount;
    strcpy_s(g_swayType, kShakeTypes[idx]);
    g_swayTypeChanged = true;
}

// ---------------------------------------------------------------- keyboard
static void OnKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (isUp) return;
    if ((int)key == g_menuKey) { if (!wasDown) g_menu = !g_menu; return; }
    if (!g_menu) return;
    Effect& e = g_fx[g_sel];
    switch (key) {
    case VK_NUMPAD8: if (!wasDown) g_sel = (g_sel + FX_COUNT - 1) % FX_COUNT; break;
    case VK_NUMPAD2: if (!wasDown) g_sel = (g_sel + 1) % FX_COUNT; break;
    case VK_NUMPAD6: e.pct = std::min(100, e.pct + 5); break;
    case VK_NUMPAD4: e.pct = std::max(0,   e.pct - 5); break;
    case VK_ADD:      e.pct = std::min(100, e.pct + 1); break;
    case VK_SUBTRACT: e.pct = std::max(0,   e.pct - 1); break;
    case VK_NUMPAD5: if (!wasDown) e.on = !e.on; break;
    case VK_NUMPAD1: if (!wasDown) CycleShakeType(-1); break;
    case VK_NUMPAD3: if (!wasDown) CycleShakeType(+1); break;
    case VK_NUMPAD7: case VK_NUMPAD9: if (!wasDown) g_smoothMode = (g_smoothMode == 1) ? 2 : 1; break;
    case VK_NUMPAD0: if (!wasDown) SaveIni(); break;
    }
}

// ---------------------------------------------------------------- math
static const float PI2 = 6.2831853f;
static const float DEG = 0.017453293f;
static float Wrap180(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }

struct V3 { float x, y, z; };
static V3 RotZ(V3 v, float deg) { float c = cosf(deg * DEG), s = sinf(deg * DEG); return { v.x * c - v.y * s, v.x * s + v.y * c, v.z }; }
static V3 RotX(V3 v, float deg) { float c = cosf(deg * DEG), s = sinf(deg * DEG); return { v.x, v.y * c - v.z * s, v.y * s + v.z * c }; }

// ---------------------------------------------------------------- state
// compatible-mode smoothing
static bool  g_havePrev = false;
static float g_expYaw, g_expPitch;
static float g_holdYaw, g_holdPitch, g_hold2Yaw, g_hold2Pitch;
static float g_carryYaw, g_carryPitch;
static float g_prevBobP, g_prevBobH;
// cinematic camera
static Cam   g_cam = 0;
static bool  g_camOn = false;
static bool  g_have = false;
static float g_a1Yaw, g_a1Pitch, g_a2Yaw, g_a2Pitch;
static float g_prevTYaw, g_prevTPitch; static V3 g_prevTPos;
static float g_aimBlend = 0.f;
static float g_ownPhase1, g_ownPhase2, g_ownAmp;
// transitions / misc
static float g_cooldown = 0.f;
static bool  g_stateInit = false, g_prevFp = false, g_prevVeh = false, g_prevSprint = false;
static Ped   g_lastPed = 0;
static float g_lookTimer = 0.f;
static float g_shakeCheck = 0.f;
static float g_swayAmp = 0.f;
static bool  g_shaking = false;
static float g_time = 0.f;

// ---- footsteps
struct Foot { int bone; float z1, z2, peak, lastStep; bool init; };
static Foot g_feet[2] = { { 14201, 0, 0, 0, -9, false },    // SKEL_L_Foot
                          { 52301, 0, 0, 0, -9, false } };  // SKEL_R_Foot
struct Impulse { bool on; float t, T, sign, amp; };
static Impulse g_imp[4];
static float g_lastAnyStep = -9.f;
static int   g_synthFoot = 0;

static void SpawnStep(float sign, float amp, float sf) {
    int slot = 0;
    for (int i = 0; i < 4; ++i) { if (!g_imp[i].on) { slot = i; break; } if (g_imp[i].t > g_imp[slot].t) slot = i; }
    g_imp[slot] = { true, 0.f, 0.30f - 0.10f * sf, sign, amp };
    g_lastAnyStep = g_time;
}
static float Env(float t, float T) {            // quick dip, smooth recovery, returns exactly to 0
    float a = 0.35f * T;
    return t < a ? sinf(1.5707963f * t / a) : cosf(1.5707963f * (t - a) / (T - a));
}
static void ClearSteps() {
    for (auto& i : g_imp) i.on = false;
    for (auto& f : g_feet) f.init = false;
}

// ---------------------------------------------------------------- helpers
static void StopSway() { if (g_shaking) { N::ShakeStop(); g_shaking = false; } g_swayAmp = 0.f; }

static void ResetSmoothing() {
    g_havePrev = false;
    g_holdYaw = g_holdPitch = g_hold2Yaw = g_hold2Pitch = 0.f;
    g_carryYaw = g_carryPitch = 0.f;
}

static void ReleaseCam() {
    if (g_camOn) {
        if (N::RenderingCam() == g_cam) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE);
        CAM::SET_CAM_ACTIVE(g_cam, FALSE);
        g_camOn = false;
    }
    g_have = false;
}

static void ResetAll() {
    ResetSmoothing();
    g_prevBobP = g_prevBobH = 0.f;
    ClearSteps();
    StopSway();
    g_cooldown = 0.f;
    g_stateInit = false;
}

// ---------------------------------------------------------------- cinematic smoothing
static void Cine(float dt, Entity ent, bool fp, float sf, float bobH, float bobP, int smPct, int swayPct) {
    Vector3 tp3 = N::CamPos(), tr3 = N::CamRot();
    V3    tPos = { tp3.x, tp3.y, tp3.z };
    float tYaw = tr3.z, tPitch = tr3.x, tRoll = tr3.y, fov = N::CamFov();

    if (g_have) {                                   // look-behind, teleport, cuts: snap instead of gliding
        float dy = fabsf(Wrap180(tYaw - g_prevTYaw)), dp = fabsf(tPitch - g_prevTPitch);
        float ex = tPos.x - g_prevTPos.x, ey = tPos.y - g_prevTPos.y, ez = tPos.z - g_prevTPos.z;
        if (dy > 50.f || dp > 40.f || ex * ex + ey * ey + ez * ez > 36.f) g_have = false;
    }
    g_prevTYaw = tYaw; g_prevTPitch = tPitch; g_prevTPos = tPos;
    if (!g_have) { g_a1Yaw = g_a2Yaw = tYaw; g_a1Pitch = g_a2Pitch = tPitch; g_have = true; }

    float eff   = 1.f - g_aimBlend;
    float lag   = powf(smPct / 100.f, 1.6f) * g_maxLagSec * eff;
    float alpha = 1.f - expf(-dt / (lag + 0.0005f));
    g_a1Yaw   = Wrap180(g_a1Yaw + Wrap180(tYaw - g_a1Yaw) * alpha);
    g_a2Yaw   = Wrap180(g_a2Yaw + Wrap180(g_a1Yaw - g_a2Yaw) * alpha);
    g_a1Pitch += (tPitch - g_a1Pitch) * alpha;
    g_a2Pitch += (g_a1Pitch - g_a2Pitch) * alpha;

    float yaw = g_a2Yaw + bobH * eff, pitch = g_a2Pitch + bobP * eff;

    if (g_cineOwnSway && swayPct > 0) {             // optional: our own sway if the game shake doesn't show on this camera
        g_ownAmp += ((0.7f + 0.3f * sf) - g_ownAmp) * std::min(1.f, dt * 3.f);
        g_ownPhase1 = fmodf(g_ownPhase1 + dt * PI2 * (0.30f + 0.25f * sf), PI2 * 100.f);
        g_ownPhase2 = fmodf(g_ownPhase2 + dt * PI2 * (0.47f + 0.35f * sf), PI2 * 100.f);
        float sk = swayPct / 100.f * g_ownAmp * eff;
        yaw   += (sinf(g_ownPhase1) * 0.6f + sinf(g_ownPhase2 * 0.53f + 1.3f) * 0.4f) * g_ownSwayYaw   * sk;
        pitch += (sinf(g_ownPhase1 * 0.8f + 0.7f) * 0.6f + sinf(g_ownPhase2 * 0.37f) * 0.4f) * g_ownSwayPitch * sk;
    }
    yaw   = Wrap180(yaw);
    pitch = std::clamp(pitch, -89.f, 89.f);

    // the copied camera is one frame old: move it along with the vehicle / character
    Vector3 vel = N::Velocity(ent);
    float lat = dt * g_latency;
    V3 pred = { tPos.x + vel.x * lat, tPos.y + vel.y * lat, tPos.z + vel.z * lat };

    V3 pos;
    if (fp) {
        pos = pred;
    } else {                                        // orbit around the character / vehicle so it stays centred
        Vector3 pv = N::Coords(ent);
        V3 pivot = { pv.x, pv.y, pv.z + 0.6f };
        V3 off   = { pred.x - pivot.x, pred.y - pivot.y, pred.z - pivot.z };
        V3 local = RotX(RotZ(off, -tYaw), -tPitch);
        V3 o2    = RotZ(RotX(local, pitch), yaw);
        pos = { pivot.x + o2.x, pivot.y + o2.y, pivot.z + o2.z };
    }

    if (!CAM::DOES_CAM_EXIST(g_cam)) g_cam = CAM::CREATE_CAM("DEFAULT_SCRIPTED_CAMERA", TRUE);
    CAM::SET_CAM_COORD(g_cam, pos.x, pos.y, pos.z);
    CAM::SET_CAM_ROT(g_cam, pitch, tRoll, yaw, 2);
    CAM::SET_CAM_FOV(g_cam, fov);
    CAM::SET_CAM_NEAR_CLIP(g_cam, fp ? g_nearClipFP : 0.15f);
    CAM::SET_CAM_FAR_CLIP(g_cam, g_farClip);
    if (!g_camOn) {
        CAM::SET_CAM_ACTIVE(g_cam, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE);
        g_camOn = true;
    }
}

// ---------------------------------------------------------------- main update
static void Update() {
    float dt = std::min(N::FrameTime(), 0.1f);
    if (dt <= 0.f) return;
    if (N::PauseMenu()) return;
    g_time += dt;

    Player pl  = N::PlayerId();
    Ped    ped = N::PlayerPed();

    // somebody else (mission camera, character switch...) owns the screen: stay out of the way
    bool ours = g_camOn && N::RenderingCam() == g_cam;
    if (!N::CamRendering() && !ours) { g_camOn = false; g_have = false; ResetAll(); g_lastPed = 0; return; }
    if (N::Cutscene() || N::SwitchActive() || N::PlayerDead(pl)) { ReleaseCam(); ResetAll(); g_lastPed = 0; return; }
    if (ped != g_lastPed) { ReleaseCam(); ResetAll(); g_lastPed = ped; g_cooldown = 2.0f; return; }

    bool inVeh   = N::InVehicle(ped) != 0;
    bool ragdoll = N::Ragdoll(ped) != 0;
    bool fp      = inVeh ? (N::VehCamView() == 4) : (N::PedCamView() == 4);
    bool aiming  = N::FreeAiming(pl) != 0;
    Entity ent   = inVeh ? (Entity)N::VehicleOf(ped) : (Entity)ped;
    if (!ent) ent = (Entity)ped;
    float speed  = N::Speed(ent);
    float sf     = std::clamp(speed / (inVeh ? 28.f : 6.5f), 0.f, 1.f);

    bool lookNow = fabsf(N::CtrlNorm(1)) > 0.0001f || fabsf(N::CtrlNorm(2)) > 0.0001f;
    if (lookNow) g_lookTimer = 0.12f; else if (g_lookTimer > 0.f) g_lookTimer -= dt;
    bool inputActive = lookNow || g_lookTimer > 0.f;
    bool sprintTP    = N::CtrlNorm(21) > 0.5f && !inVeh && !fp;

    // leave the camera alone while the game transitions (view change, vehicle in/out, sprint start/stop)
    if (g_stateInit) {
        float cd = 0.f;
        if (fp != g_prevFp || inVeh != g_prevVeh) cd = 1.2f;
        else if (sprintTP != g_prevSprint)        cd = 1.5f;
        if (cd > 0.f) { ResetSmoothing(); ReleaseCam(); g_cooldown = std::max(g_cooldown, cd); }
    }
    g_prevFp = fp; g_prevVeh = inVeh; g_prevSprint = sprintTP; g_stateInit = true;
    if (g_cooldown > 0.f) g_cooldown -= dt;

    // ---- sway: the game's own slow wobble shake ----
    const Effect& sw = g_fx[FX_SWAY];
    if (g_shaking && g_swayTypeChanged) { N::ShakeStop(); g_shaking = false; }
    g_swayTypeChanged = false;
    g_shakeCheck += dt;
    if (g_shaking && g_shakeCheck > 0.3f) {            // the game clears shakes on view changes: start again
        g_shakeCheck = 0.f;
        if (!N::IsShaking()) g_shaking = false;
    }
    if (sw.on && sw.pct > 0 && !ragdoll) {
        g_swayAmp += ((0.7f + 0.3f * sf) - g_swayAmp) * std::min(1.f, dt * 3.f);
        float amp = (sw.pct / 100.f) * g_swayMaxAmp * g_swayAmp;
        if (!g_shaking) { N::ShakeStart(g_swayType, amp); g_shaking = true; g_shakeCheck = 0.f; }
        N::ShakeAmp(amp);
    } else StopSway();

    // ---- head bob: one bump for every footstep (watches the feet bones) ----
    const Effect& bo = g_fx[FX_BOB];
    bool onFoot  = !inVeh && !ragdoll;
    bool bobWant = bo.on && bo.pct > 0 && onFoot && fp && !N::Falling(ped) && !aiming;
    if (onFoot) {
        float rootZ = N::Coords(ped).z;
        for (int i = 0; i < 2; ++i) {
            Foot& f = g_feet[i];
            float zr = N::Bone(ped, f.bone).z - rootZ;
            if (f.init) {
                if (zr > f.peak) f.peak = zr; else f.peak = std::max(zr, f.peak - 0.25f * dt);
                bool lowest = (f.z2 > f.z1 + 0.0005f) && (zr >= f.z1 - 0.0005f);   // the foot just reached its lowest point
                if (lowest && (f.peak - f.z1) > 0.04f && (g_time - f.lastStep) > 0.14f) {
                    f.lastStep = g_time; f.peak = f.z1;
                    if (bobWant && speed > 0.6f) SpawnStep(i == 0 ? 1.f : -1.f, 0.5f + 0.5f * sf, sf);
                }
            }
            f.z2 = f.z1; f.z1 = zr; f.init = true;
        }
        // fallback if the feet can't be read: steady cadence while moving
        if (bobWant && speed > 1.2f && (g_time - g_lastAnyStep) > 0.8f) {
            g_synthFoot ^= 1;
            SpawnStep(g_synthFoot ? 1.f : -1.f, 0.5f + 0.5f * sf, sf);
        }
    } else ClearSteps();

    float sumP = 0.f, sumH = 0.f; bool bobActive = false;
    for (auto& i : g_imp) {
        if (!i.on) continue;
        i.t += dt;
        if (i.t >= i.T) { i.on = false; continue; }
        float e = Env(i.t, i.T) * i.amp;
        sumP += e; sumH += e * i.sign; bobActive = true;
    }
    float bk   = bo.pct / 100.f;
    float bobP = -sumP * g_bobPitchDeg * bk;
    float bobH =  sumH * g_bobHeadDeg  * bk;

    // ---- cinematic smoothing: smoothed copy of the game camera ----
    const Effect& sm = g_fx[FX_SMOOTH];
    bool smoothOn = sm.on && sm.pct > 0;
    g_aimBlend += ((aiming ? 1.f : 0.f) - g_aimBlend) * std::min(1.f, dt * 10.f);
    bool cine = g_smoothMode == 2 && smoothOn && g_cooldown <= 0.f && !sprintTP && !ragdoll &&
                !(fp && !g_fpSmooth) && !(aiming && g_aimBlend > 0.99f);
    if (cine) {
        Cine(dt, ent, fp, sf, bobH, bobP, sm.pct, sw.on ? sw.pct : 0);
        return;
    }
    if (g_camOn) ReleaseCam();

    // ---- compatible smoothing + bobbing: small corrections written to the game camera ----
    if (g_cooldown > 0.f || (sprintTP && !g_smoothSprint)) { ResetSmoothing(); return; }

    bool smoothActive = g_smoothMode == 1 && smoothOn && !aiming && !ragdoll;
    Vector3 rot = N::CamRot();
    float yaw = rot.z, pitch = rot.x;
    bool pinFP = fp && !inVeh && bobActive;               // first person on foot: the camera only moves with your input

    float dYaw = 0.f, dPitch = 0.f, pinY = 0.f, pinP = 0.f;
    if (g_havePrev) {
        float rawY = Wrap180(yaw - g_expYaw), rawP = pitch - g_expPitch;
        if (fabsf(rawY) > 30.f || fabsf(rawP) > 30.f) {
            ResetSmoothing(); g_cooldown = std::max(g_cooldown, 0.5f); smoothActive = false;
        } else if (inputActive) {
            dYaw = rawY; dPitch = rawP;
        } else if (pinFP) {                               // no input: undo any slow drift while bobbing
            pinY = -rawY; pinP = -rawP;
        }
    }

    float corrYaw = 0.f, corrPitch = 0.f;
    if (smoothActive) {
        float kk    = sm.pct / 100.f;
        float alpha = 1.f - expf(-dt / (powf(kk, 1.6f) * g_maxLagSec + 0.001f));
        float inP   = g_smoothPitch ? dPitch : 0.f;
        g_holdYaw += dYaw; g_holdPitch += inP;
        float r1Y = g_holdYaw * alpha, r1P = g_holdPitch * alpha;
        g_holdYaw -= r1Y; g_holdPitch -= r1P;
        g_hold2Yaw += r1Y; g_hold2Pitch += r1P;
        float r2Y = g_hold2Yaw * alpha, r2P = g_hold2Pitch * alpha;
        g_hold2Yaw -= r2Y; g_hold2Pitch -= r2P;
        corrYaw = r2Y - dYaw; corrPitch = r2P - inP;
    } else {
        corrYaw = g_holdYaw + g_hold2Yaw; corrPitch = g_holdPitch + g_hold2Pitch;
        g_holdYaw = g_holdPitch = g_hold2Yaw = g_hold2Pitch = 0.f;
    }
    corrYaw   += (bobH - g_prevBobH) + pinY;
    corrPitch += (bobP - g_prevBobP) + pinP;
    g_prevBobH = bobH; g_prevBobP = bobP;

    float cY = corrYaw + g_carryYaw, cP = corrPitch + g_carryPitch;
    bool wy = fabsf(cY) > 0.002f, wp = fabsf(cP) > 0.002f;
    if (wy) N::SetRelHeading(Wrap180(N::RelHeading() + cY));
    if (wp) N::SetRelPitch(std::clamp(N::RelPitch() + cP, -89.f, 89.f));
    g_expYaw   = wy ? Wrap180(yaw + cY) : yaw;
    g_expPitch = wp ? std::clamp(pitch + cP, -89.f, 89.f) : pitch;
    g_carryYaw   = wy ? 0.f : cY;
    g_carryPitch = wp ? 0.f : cP;
    g_havePrev = true;
}

// ---------------------------------------------------------------- menu
static void DrawMenu() {
    if (!g_menu) return;
    const float x = 0.02f, y = 0.05f, w = 0.27f;
    const float rowH[FX_COUNT] = { 0.074f, 0.074f, 0.052f };
    float total = 0.045f + rowH[0] + rowH[1] + rowH[2] + 0.06f;
    N::DrawRect(x + w / 2, y + total / 2, w, total, 0, 0, 0, 170);
    N::Text("CAMERA OVERHAUL", x + 0.01f, y + 0.005f, 0.45f, 255, 255, 255);

    float ry = y + 0.045f;
    for (int i = 0; i < FX_COUNT; ++i) {
        bool sel = (i == g_sel);
        if (sel) N::DrawRect(x + w / 2, ry + rowH[i] / 2 - 0.002f, w - 0.01f, rowH[i] - 0.004f, 255, 255, 255, 40);

        int r = g_fx[i].on ? 120 : 160, g = g_fx[i].on ? 255 : 160, b = g_fx[i].on ? 120 : 160;
        char line[96];
        sprintf_s(line, "%s  %s", kName[i], g_fx[i].on ? "ON" : "OFF");
        N::Text(line, x + 0.01f, ry, 0.34f, r, g, b);
        N::Text(kScope[i], x + 0.01f, ry + 0.022f, 0.22f, 180, 180, 180);

        if (i == FX_SMOOTH) {
            sprintf_s(line, "Mode: %s  (Num7/9)", g_smoothMode == 2 ? "Cinematic" : "Compatible");
            N::Text(line, x + 0.01f, ry + 0.042f, 0.23f, 255, 220, 120);
        } else if (i == FX_SWAY) {
            sprintf_s(line, "Type: %s  (Num1/3)", g_swayType);
            N::Text(line, x + 0.01f, ry + 0.042f, 0.23f, 255, 220, 120);
        }

        float bx = x + 0.16f, bw = 0.075f;
        N::DrawRect(bx + bw / 2, ry + 0.014f, bw, 0.012f, 60, 60, 60, 220);
        float fw = bw * g_fx[i].pct / 100.f;
        if (fw > 0.f) N::DrawRect(bx + fw / 2, ry + 0.014f, fw, 0.012f, 80, 200, 255, 230);
        sprintf_s(line, "%d%%", g_fx[i].pct);
        N::Text(line, bx + bw + 0.006f, ry, 0.30f, 255, 255, 255);
        ry += rowH[i];
    }
    N::Text("Num8/2 select   Num4/6 -/+5%   Num+/- 1%", x + 0.01f, ry + 0.005f, 0.22f, 200, 200, 200);
    N::Text(GetTickCount() < g_savedMsgUntil ? "Saved to ini" : "Num5 on/off   Num0 save   F10 close",
            x + 0.01f, ry + 0.025f, 0.22f, 200, 200, 200);
}

// ---------------------------------------------------------------- entry
static void ScriptMain() {
    LoadIni();
    while (true) {
        Update();
        DrawMenu();
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        g_module = hInst;
        scriptRegister(hInst, ScriptMain);
        keyboardHandlerRegister(OnKey);
        break;
    case DLL_PROCESS_DETACH:
        keyboardHandlerUnregister(OnKey);
        scriptUnregister(hInst);
        break;
    }
    return TRUE;
}
