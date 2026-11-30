// Camera Overhaul - GTA V (Script Hook V)
//
//  - Smoothing   : on foot + in vehicles, 1st + 3rd person. Nudges the game camera, so QuantV effects stay.
//  - Sway        : slow sway using the game's own camera shake (type is its own menu option)
//  - Head bobbing: 1st person on foot, locked to your footsteps
// Menu: F10. Numpad: 8/2 select row, 4/6 change (intensity or sway type), -/+ (num) +/-1,
//                    5 on/off, 0 save.

#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <cstdarg>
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
    inline float CtrlRaw(int c) { return invoke<float>(0x11E65974A982637CULL, 0, c); }          // GET_DISABLED_CONTROL_NORMAL
    inline float CtrlGrp(int g, int c)  { return invoke<float>(0xEC3C9B8D5327B563ULL, g, c); }   // GET_CONTROL_NORMAL(group, control)
    inline float CtrlGrpD(int g, int c) { return invoke<float>(0x11E65974A982637CULL, g, c); }   // GET_DISABLED_CONTROL_NORMAL(group, control)
    inline void  CtrlSet(int c, float v) { invoke<Void>(0xE8A25867FBA3B05EULL, 0, c, v); }   // SET_CONTROL_VALUE_NEXT_FRAME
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
enum { ROW_SMOOTH = 0, ROW_SWAY = 1, ROW_TYPE = 2, ROW_BOB = 3, ROW_METHOD = 4, ROW_COUNT = 5 };
static const int kRowFx[ROW_COUNT] = { FX_SMOOTH, FX_SWAY, -1, FX_BOB, -1 };   // -1 = selector row (sway type)
struct Effect { bool on; int pct; };

static HMODULE g_module;
static char    g_iniPath[MAX_PATH];
static char    g_logPath[MAX_PATH];
static int     g_logLines = 0;
static void Log(const char*, ...) {}        // logging removed: nothing is written to disk
static Effect  g_fx[FX_COUNT] = { {true, 40}, {true, 50}, {true, 50} };
static const char* kSection[FX_COUNT] = { "Smoothing", "Sway", "HeadBobbing" };
static const char* kName[FX_COUNT]    = { "Camera Smoothing", "Camera Sway", "Head Bobbing" };
static const char* kScope[FX_COUNT]   = { "1st+3rd, foot+vehicle", "1st+3rd, foot+vehicle", "1st person, every footstep" };

static const char* kShakeTypes[] = { "DRUNK_SHAKE", "FAMILY5_DRUG_TRIP_SHAKE",
                                     "ROAD_VIBRATION_SHAKE", "HAND_SHAKE" };
static const int kShakeCount = (int)(sizeof(kShakeTypes) / sizeof(kShakeTypes[0]));

static int   g_menuKey      = VK_F10;
static int   g_smoothPitch  = 0;       // compatible mode: also smooth up/down (can drift)
static int   g_smoothSprint = 0;       // compatible mode: keep smoothing while sprinting in third person
static float g_blurBoost = 0.f;          // ini: MotionBlurBoost (experimental, 0 = off)
static int   g_inputSmoothing = 1;      // 1 = smooth the look INPUT (no camera writes, keeps motion blur + QuantV), 0 = old camera nudging
static float g_maxLagSec    = 0.30f;   // smoothing time constant per stage at 100% (2 stages)
static int   g_fpEffects    = 1;       // smoothing + bobbing in first person (0 = leave first person untouched)
static char  g_swayType[48] = "DRUNK_SHAKE";
static bool  g_swayTypeChanged = false;
static float g_swayMaxAmp   = 2.00f;
static int   g_feedFwd     = 1;       // compatible mode: smooth this frame's input, not last frame's
static float g_writeEps     = 0.002f;   // compatible mode: smallest camera correction (degrees) that is written to the game
static float g_bobPitchDeg  = 0.30f;   // dip at every footstep at 100%

static bool  g_menu = false;
static int   g_sel  = 0;
static DWORD g_savedMsgUntil = 0;

static void LoadIni() {
    GetModuleFileNameA(g_module, g_iniPath, MAX_PATH);
    char* dot = strrchr(g_iniPath, '.');
    if (dot) strcpy_s(dot, g_iniPath + MAX_PATH - dot, ".ini");
    strcpy_s(g_logPath, g_iniPath);
    { char* d2 = strrchr(g_logPath, '.'); if (d2) strcpy_s(d2, g_logPath + MAX_PATH - d2, ".log"); }

    g_menuKey = GetPrivateProfileIntA("General", "MenuKeyVK", VK_F10, g_iniPath);
    for (int i = 0; i < FX_COUNT; ++i) {
        g_fx[i].on  = GetPrivateProfileIntA(kSection[i], "Enabled", g_fx[i].on, g_iniPath) != 0;
        g_fx[i].pct = std::clamp((int)GetPrivateProfileIntA(kSection[i], "Intensity", g_fx[i].pct, g_iniPath), 0, 100);
    }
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
    g_inputSmoothing = GetPrivateProfileIntA("Tuning", "InputSmoothing", 1, g_iniPath);
    g_blurBoost = f("MotionBlurBoost", g_blurBoost);
    g_fpEffects    = GetPrivateProfileIntA("Tuning", "FirstPersonEffects", 1, g_iniPath);
    g_smoothPitch  = GetPrivateProfileIntA("Tuning", "SmoothPitch", 0, g_iniPath);
    g_smoothSprint = GetPrivateProfileIntA("Tuning", "SmoothWhileSprinting", 0, g_iniPath);
    g_swayMaxAmp   = f("SwayMaxAmplitude", g_swayMaxAmp);
    g_writeEps     = f("WriteThresholdDegrees", g_writeEps);
    g_feedFwd      = GetPrivateProfileIntA("Tuning", "FeedForward", 1, g_iniPath);
    g_bobPitchDeg  = f("BobPitchDegrees", g_bobPitchDeg);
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
static void CycleMethod(int dir);
static void OnKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (isUp) return;
    if ((int)key == g_menuKey) { if (!wasDown) g_menu = !g_menu; return; }
    if (!g_menu) return;
    bool selector = (kRowFx[g_sel] < 0);
    Effect* e = selector ? nullptr : &g_fx[kRowFx[g_sel]];
    switch (key) {
    case VK_NUMPAD8: if (!wasDown) g_sel = (g_sel + ROW_COUNT - 1) % ROW_COUNT; break;
    case VK_NUMPAD2: if (!wasDown) g_sel = (g_sel + 1) % ROW_COUNT; break;
    case VK_NUMPAD6: case VK_NUMPAD4: {
        int dir = (key == VK_NUMPAD6) ? +1 : -1;
        if (g_sel == ROW_TYPE) { if (!wasDown) CycleShakeType(dir); }
        else if (g_sel == ROW_METHOD) { if (!wasDown) CycleMethod(dir); }
        else e->pct = std::clamp(e->pct + dir * 5, 0, 100);
        break;
    }
    case VK_ADD:      if (e) e->pct = std::min(100, e->pct + 1); break;
    case VK_SUBTRACT: if (e) e->pct = std::max(0, e->pct - 1); break;
    case VK_NUMPAD5: if (e && !wasDown) e->on = !e->on; break;
    case VK_NUMPAD0: if (!wasDown) SaveIni(); break;
    }
}

// ---------------------------------------------------------------- math
static const float PI  = 3.1415927f;
static const float PI2 = 6.2831853f;
static const float DEG = 0.017453293f;
static float Wrap180(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }
static float WrapPi(float a)  { while (a > PI) a -= PI2; while (a < -PI) a += PI2; return a; }


// ---------------------------------------------------------------- state

static float g_cooldown = 0.f;
static bool  g_stateInit = false, g_prevFp = false, g_prevVeh = false, g_prevSprint = false;
static bool  g_fpLike = false;
static int   g_prevView = -2;
static Ped   g_lastPed = 0;
static float g_shakeCheck = 0.f, g_swayAmp = 0.f;
static int   g_shakeMiss = 0;
static float g_gameFxHold = 0.f, g_prevDist = 0.f, g_distRate = 0.f;
static bool  g_haveDist = false;
static bool  g_shaking = false;
static float g_time = 0.f;

// bobbing, locked to the footsteps
struct Foot { int bone; float z1, z2, peak, lastStep; bool init; };
static Foot  g_feet[2] = { { 14201, 0, 0, 0, -9, false },    // SKEL_L_Foot
                           { 52301, 0, 0, 0, -9, false } };  // SKEL_R_Foot
static float g_bobPhase = 0.f, g_bobAmp = 0.f, g_phasePending = 0.f;
// bob springs: every footstep kicks a damped spring, so the camera only moves when a foot lands (1 = peak)
static float g_spP = 0.f, g_spPv = 0.f, g_stepTimer = 0.f;
static int   g_nextFoot = 0;
// compatible mode
static bool  g_havePrev = false;
static float g_expYaw, g_expPitch;
static float g_holdYaw, g_holdPitch, g_hold2Yaw, g_hold2Pitch;
static float g_carryYaw, g_carryPitch;
static float g_ctrlYPrev = 0.f, g_ctrlPPrev = 0.f;                 // look input of the previous frame
static float g_sxyY = 0.f, g_sxxY = 0.f, g_sxyP = 0.f, g_sxxP = 0.f; // learned "degrees per unit of look input"
static float g_prevBobP, g_prevBobH;
static float g_lookTimer = 0.f;

static void StopSway() { if (g_shaking) { N::ShakeStop(); g_shaking = false; } g_swayAmp = 0.f; }

// input smoothing: the smoothed look value is fed to the game as its look input instead of writing to the camera
static int   g_inpMode = 0;            // 0 = checking the raw input source (old smoothing meanwhile), 1 = active, 2 = unavailable
static const int NSRC = 6;
static int   g_sGood[NSRC] = { 0 }, g_sBad[NSRC] = { 0 }, g_valN = 0;   // how well each raw look source matched the real input before we injected
static bool  g_sDead[NSRC] = { false };                                   // sources that turned out to just echo our own injected value
static float g_inS1 = 0.f, g_inS2 = 0.f, g_vPrev1 = 0.f, g_vPrev2 = 0.f, g_prevYawInj = 0.f;
static float g_ixy1 = 0.f, g_ixx1 = 0.f, g_ixy2 = 0.f, g_ixx2 = 0.f;
static bool  g_havePrevYawInj = false, g_prevUseRel = false;
static float g_vehTransit = 0.f, g_noHoldTimer = 0.f;
static int   g_src = 0, g_fbCount = 0, g_hwCount = 0;        // raw look source: 0 = look-right/left-only controls, 1 = disabled-control read
static float g_wH = 0.f, g_wP = 0.f, g_wAge = 0.f;           // what we last wrote ourselves (never re-read: the getter may contain the shake)
static bool  g_wValidH = false, g_wValidP = false;

// the raw mouse look value, read through different input paths. Injection goes into input group 0, so the other groups
// (frontend / camera) are the most likely to still show the real mouse. The first one that proves independent is used.
static float SrcVal(int i) {
    switch (i) {
    case 0:  return std::clamp(N::CtrlNorm(6) - N::CtrlNorm(5), -1.f, 1.f);   // look-right-only minus look-left-only (group 0)
    case 1:  return std::clamp(N::CtrlRaw(1), -1.f, 1.f);                       // disabled-control read (group 0)
    case 2:  return std::clamp(N::CtrlGrp(2, 1), -1.f, 1.f);                    // look axis through the frontend input group
    case 3:  return std::clamp(N::CtrlGrpD(2, 1), -1.f, 1.f);
    case 4:  return std::clamp(N::CtrlGrp(1, 1), -1.f, 1.f);                    // look axis through the camera input group
    default: return std::clamp(N::CtrlGrpD(1, 1), -1.f, 1.f);
    }
}
static const int kSrcOrder[NSRC] = { 2, 3, 4, 5, 0, 1 };                       // prefer the groups we do not inject into
static int PickSource() {
    for (int k = 0; k < NSRC; ++k) {
        int i = kSrcOrder[k];
        if (!g_sDead[i] && g_sGood[i] >= 30 && g_sGood[i] >= g_sBad[i] * 9) return i;
    }
    return -1;
}

static int g_method = 0;                                   // test switch (F10 menu): 0 = auto, 1 = input only (never writes the camera), 2 = camera only
static const char* kMethodNames[3] = { "Auto", "Input only", "Camera only" };

static void ResetSmoothing() {
    g_inS1 = g_inS2 = 0.f; g_vPrev1 = g_vPrev2 = 0.f; g_havePrevYawInj = false;
    g_wValidH = g_wValidP = false;
    g_havePrev = false;
    g_holdYaw = g_holdPitch = g_hold2Yaw = g_hold2Pitch = 0.f;
    g_carryYaw = g_carryPitch = 0.f;
}

static void CycleMethod(int dir) {
    g_method = (g_method + dir + 3) % 3;
    ResetSmoothing();
    for (int i = 0; i < NSRC; ++i) { g_sGood[i] = g_sBad[i] = 0; g_sDead[i] = false; }
    g_valN = 0; g_fbCount = g_hwCount = 0;
    g_inpMode = (g_method == 2) ? 2 : 0;                    // camera only: skip input mode;  otherwise test the input sources again
}

// the learned "degrees per unit of look input" differs between first / third person and foot / vehicle,
// so it must be forgotten whenever the view changes
static void ResetGains() {
    g_sxyY = g_sxxY = g_sxyP = g_sxxP = 0.f;
    g_ctrlYPrev = g_ctrlPPrev = 0.f;
}

static void ResetAll() {
    ResetSmoothing();
    ResetGains();
    g_spP = g_spPv = 0.f; g_stepTimer = 0.f; g_nextFoot = 0;
    g_haveDist = false; g_distRate = 0.f; g_gameFxHold = 0.f; g_shakeMiss = 0; g_vehTransit = 0.f;
    g_ixy1 = g_ixx1 = g_ixy2 = g_ixx2 = 0.f;
    g_prevBobP = g_prevBobH = 0.f;
    g_phasePending = 0.f;
    for (auto& f : g_feet) f.init = false;
    g_bobAmp = 0.f;
    StopSway();
    g_cooldown = 0.f;
    g_stateInit = false;
}

// ---------------------------------------------------------------- head bob (one kick per footstep)
static void BobKick(int foot) {
    const float wP = PI2 * 3.2f;
    g_spPv += -1.83f * wP * 2.0f;                      // dip at the footstep (swing 0 .. -2, same size as the old -1 .. +1)
    g_stepTimer = 0.f;
    g_nextFoot = 1 - foot;
}

static void BobSprings(float dt) {
    const float wP = PI2 * 3.2f, zP = 0.5f;
    int n = std::clamp((int)ceilf(dt / 0.008f), 1, 16);
    float h = dt / n;
    for (int i = 0; i < n; ++i) {
        g_spPv += (-wP * wP * g_spP - 2.f * zP * wP * g_spPv) * h;  g_spP += g_spPv * h;
    }
}

// ---------------------------------------------------------------- smoothed camera
struct Fx { float bobH, bobP; int smPct; int swayPct; };

// ---------------------------------------------------------------- main update
static void Update() {
    float dt = std::min(N::FrameTime(), 0.1f);
    if (dt <= 0.f) return;
    if (N::PauseMenu()) return;
    g_time += dt;

    Player pl  = N::PlayerId();
    Ped    ped = N::PlayerPed();

    // character switch / cutscene / death / new character: forget everything and start clean
    if (N::Cutscene() || N::SwitchActive()) { ResetAll(); g_lastPed = 0; return; }
    if (N::PlayerDead(pl)) { ResetAll(); g_lastPed = 0; return; }
    if (ped != g_lastPed) { ResetAll(); g_lastPed = ped; g_cooldown = 1.0f; return; }

    // somebody else (mission camera...) owns the screen: stay out of the way
    if (!N::CamRendering()) { ResetSmoothing(); return; }

    bool inVeh   = N::InVehicle(ped) != 0;
    bool ragdoll = N::Ragdoll(ped) != 0;
    bool aiming  = N::FreeAiming(pl) != 0;
    Entity ent   = inVeh ? (Entity)N::VehicleOf(ped) : (Entity)ped;
    if (!ent) ent = (Entity)ped;
    float speed  = N::Speed(ent);
    float sf     = std::clamp(speed / (inVeh ? 28.f : 6.5f), 0.f, 1.f);

    // first person? (view mode, or the camera sits right at the character's head)
    int  view   = inVeh ? N::VehCamView() : N::PedCamView();
    bool viewFp = (view == 4);
    bool viewTp = (view >= 0 && view <= 2);                    // the game says: third person (close / medium / far)
    if (viewTp) g_fpLike = false;                              // never treat a third person view as first person
    else {
        Vector3 c = N::CamPos(), h = N::Bone(ped, 31086);      // SKEL_Head
        float dx = c.x - h.x, dy = c.y - h.y, dz = c.z - h.z;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < 0.8f * 0.8f) g_fpLike = true; else if (d2 > 1.4f * 1.4f) g_fpLike = false;
    }
    bool fp = viewFp || g_fpLike;

    bool lookNow = fabsf(N::CtrlNorm(1)) > 0.0001f || fabsf(N::CtrlNorm(2)) > 0.0001f;
    if (lookNow) g_lookTimer = 0.12f; else if (g_lookTimer > 0.f) g_lookTimer -= dt;
    bool inputActive = lookNow || g_lookTimer > 0.f;
    bool moveInput = fabsf(N::CtrlNorm(30)) > 0.1f || fabsf(N::CtrlNorm(31)) > 0.1f;   // you are actually walking
    bool sprintTP = N::CtrlNorm(21) > 0.5f && !inVeh && !fp;

    // game-driven camera zoom (sprint pull-back, jump, vehicle in/out): writing to the game camera snaps its blend,
    // so with the old camera-writing smoothing we stay out until it has settled
    {
        if (inVeh != g_prevVeh) { g_vehTransit = 3.0f; g_haveDist = false; }   // getting in / out of a vehicle
        else if (g_vehTransit > 0.f) g_vehTransit -= dt;
        Vector3 cc = N::CamPos(), ec = N::Coords(ent);
        float gx = cc.x - ec.x, gy = cc.y - ec.y, gz = cc.z - ec.z;
        float dist = sqrtf(gx * gx + gy * gy + gz * gz);
        float rate = (g_haveDist && dt > 0.004f) ? (dist - g_prevDist) / dt : 0.f;
        g_prevDist = dist; g_haveDist = true;
        g_distRate += (rate - g_distRate) * std::min(1.f, dt * 12.f);
        if (g_stateInit && (fp != g_prevFp || view != g_prevView)) g_noHoldTimer = 1.5f;   // view switch: smoothing should resume at once
        else if (g_noHoldTimer > 0.f) g_noHoldTimer -= dt;
        bool zooming = g_noHoldTimer <= 0.f && fabsf(g_distRate) > (inVeh ? 3.0f : 1.5f);
        bool gfx = !fp && (zooming || g_vehTransit > 2.5f || (g_vehTransit > 0.f && g_noHoldTimer <= 0.f && fabsf(g_distRate) > 0.4f) ||
                           (!inVeh && (PED::IS_PED_JUMPING(ped) != 0 || N::Falling(ped) || (sprintTP && !g_smoothSprint))));
        if (gfx) g_gameFxHold = 0.35f; else if (g_gameFxHold > 0.f) g_gameFxHold -= dt;
    }

    // leave the camera alone while the game transitions (view change, vehicle in/out, sprint start/stop)
    if (g_stateInit) {
        float cd = 0.f;
        if (inVeh != g_prevVeh) cd = 0.5f;
        else if (fp != g_prevFp) cd = 0.01f;                // first <-> third person
        else if (sprintTP != g_prevSprint)        cd = 0.3f;
        if (view != g_prevView) cd = std::max(cd, 0.01f);   // V pressed: let the game do its own camera transition untouched
        if (cd > 0.f) { ResetSmoothing(); ResetGains(); g_cooldown = std::max(g_cooldown, cd); }
    }
    g_prevFp = fp; g_prevVeh = inVeh; g_prevSprint = sprintTP; g_prevView = view; g_stateInit = true;
    if (g_cooldown > 0.f) g_cooldown -= dt;

    // ---- sway: the game's own slow wobble shake ----
    const Effect& sw = g_fx[FX_SWAY];
    if (g_shaking && g_swayTypeChanged) { N::ShakeStop(); g_shaking = false; }
    g_swayTypeChanged = false;
    g_shakeCheck += dt;
    if (g_shaking && g_shakeCheck > 0.3f) {            // the game clears shakes on view changes: start again (softly)
        g_shakeCheck = 0.f;
        if (!N::IsShaking()) { if (++g_shakeMiss >= 2) { g_shaking = false; g_swayAmp = 0.f; g_shakeMiss = 0; } }
        else g_shakeMiss = 0;
    }
    if (sw.on && sw.pct > 0 && !ragdoll && g_cooldown > 0.f && !g_shaking) {
        // wait: the game just cleared the shake during a view change; start it again after the transition
    } else if (sw.on && sw.pct > 0 && !ragdoll) {
        g_swayAmp += ((fp ? 0.85f : (0.7f + 0.3f * sf)) - g_swayAmp) * std::min(1.f, dt * 3.f);   // first person: constant, no pumping with speed
        float amp = (sw.pct / 100.f) * g_swayMaxAmp * g_swayAmp;
        if (!g_shaking) { N::ShakeStart(g_swayType, amp); g_shaking = true; g_shakeCheck = 0.f; }
        N::ShakeAmp(amp);
    } else StopSway();

    // ---- head bobbing: smooth bob whose phase is gently locked to the footsteps ----
    const Effect& bo = g_fx[FX_BOB];
    bool onFoot  = !inVeh && !ragdoll;
    bool bobWant = bo.on && bo.pct > 0 && onFoot && fp && !N::Falling(ped) && !aiming && speed > 0.8f && moveInput;
    float f_cycle = 0.9f + 0.8f * sf;                                   // one cycle = left step + right step
    float stepInterval = 0.5f / f_cycle;                                // seconds between two footsteps
    if (onFoot) {
        float rootZ = N::Coords(ped).z;
        for (int i = 0; i < 2; ++i) {
            Foot& f = g_feet[i];
            float zr = N::Bone(ped, f.bone).z - rootZ;
            if (f.init) {
                if (zr > f.peak) f.peak = zr; else f.peak = std::max(zr, f.peak - 0.25f * dt);
                bool lowest = (f.z2 > f.z1 + 0.0005f) && (zr >= f.z1 - 0.0005f);   // the foot just landed
                if (lowest && (f.peak - f.z1) > 0.05f && (g_time - f.lastStep) > 0.14f) {
                    f.lastStep = g_time; f.peak = f.z1;
                    if (bobWant && speed > 1.0f) BobKick(i);            // the bob happens exactly when this foot lands
                }
            }
            f.z2 = f.z1; f.z1 = zr; f.init = true;
        }
    } else for (auto& f : g_feet) f.init = false;
    // if a footstep was missed (detection is not perfect), keep the rhythm with a timer so the bob never stops or doubles up
    if (bobWant) { g_stepTimer += dt; if (g_stepTimer > stepInterval * 1.5f) BobKick(g_nextFoot); }
    else g_stepTimer = 0.f;
    BobSprings(dt);

    g_bobAmp += ((bobWant ? (0.45f + 0.55f * sf) : 0.f) - g_bobAmp) * std::min(1.f, dt * 6.f);
    if (g_bobAmp < 0.002f) g_bobAmp = 0.f;
    float bk = bo.pct / 100.f * g_bobAmp;
    Fx fx;
    fx.bobP =  g_spP * g_bobPitchDeg * bk;       // dip only when a foot lands, then settles back to exactly zero
    fx.bobH =  0.f;                              // no sideways lean: in first person the body follows the camera heading, so it would steer you

    const Effect& sm = g_fx[FX_SMOOTH];
    fx.smPct   = (sm.on && sm.pct > 0) ? sm.pct : 0;
    fx.swayPct = sw.on ? sw.pct : 0;
    bool fpOff = fp && !g_fpEffects;

    // ================= Compatible: small corrections written to the game camera =================
    if (g_cooldown > 0.f || (sprintTP && !g_smoothSprint) || fpOff || (g_gameFxHold > 0.f && !(g_inputSmoothing && g_inpMode == 1))) { ResetSmoothing(); return; }

    bool smoothActive = fx.smPct > 0 && !aiming && !ragdoll;
    if (g_blurBoost > 0.f && smoothActive) {                         // experimental: ask the gameplay camera for more motion blur this frame
        invoke<Void>(0x487A82C650EB7799ULL, g_blurBoost);            // SET_GAMEPLAY_CAM_MOTION_BLUR_SCALING_THIS_UPDATE
        invoke<Void>(0x0225778816FDC28CULL, 1.0f);                   // SET_GAMEPLAY_CAM_MAX_MOTION_BLUR_STRENGTH_THIS_UPDATE
    }
    if (g_method == 1 && g_inpMode != 1) smoothActive = false;   // "input only": never fall back to writing the camera
    Vector3 rot = N::CamRot();
    // vehicle: the world angle also moves with the vehicle -> use angles relative to the vehicle
    bool useRel = inVeh;
    if (useRel != g_prevUseRel) { g_prevUseRel = useRel; g_havePrev = false; g_havePrevYawInj = false; }
    float yaw = useRel ? N::RelHeading() : rot.z, pitch = useRel ? N::RelPitch() : rot.x;
    float ctrlY = N::CtrlNorm(1), ctrlP = N::CtrlNorm(2);               // look input of THIS frame (the camera has not moved with it yet)
    bool pinFP = fp && !inVeh && g_bobAmp > 0.f && !g_shaking;           // first person on foot: the camera only moves with your input

    // ---- input smoothing: feed the game a smoothed look value instead of writing to the camera. A camera write makes the game
    // treat the frame as a camera cut (motion blur + QuantV effects switch off, zoom blends snap); a changed input does not.
    if (g_inputSmoothing && g_inpMode == 0 && fabsf(ctrlY) > 0.02f) {       // before injecting: which raw sources follow the real mouse?
        for (int i = 0; i < NSRC; ++i)
            if (fabsf(SrcVal(i) - ctrlY) < 0.3f * fabsf(ctrlY) + 0.006f) ++g_sGood[i]; else ++g_sBad[i];
        ++g_valN;
        float kref = (g_sxxY > 1e-3f) ? g_sxyY / g_sxxY : 0.f;
        if (g_valN >= 40 && fabsf(kref) > 0.01f) {
            int pick = PickSource();
            if (pick >= 0) {
                g_src = pick; g_inpMode = 1; ResetSmoothing(); g_ixy1 = g_ixx1 = g_ixy2 = g_ixx2 = 0.f; g_fbCount = g_hwCount = 0;
                Log("input smoothing: using raw source %d (kref=%.3f)", pick, kref);
            } else if (g_valN >= 120) { g_inpMode = 2; Log("input smoothing unavailable: no raw source follows the mouse"); }
        }
    }
    const bool injectOk = g_inputSmoothing && (g_inpMode == 1 || g_inpMode == 3);
    const float kRefY = (g_sxxY > 1e-3f) ? g_sxyY / g_sxxY : 0.f;
    const bool injectNow = injectOk && smoothActive;

    float dYaw = 0.f, dPitch = 0.f, pinY = 0.f, pinP = 0.f;
    if (g_havePrev) {
        float rawY = Wrap180(yaw - g_expYaw), rawP = pitch - g_expPitch;
        if (fabsf(rawY) > 30.f || fabsf(rawP) > 30.f) {    // look-behind / cut / teleport: don't touch
            ResetSmoothing(); g_cooldown = std::max(g_cooldown, 0.5f); smoothActive = false;
        } else {
            // learn how many degrees one unit of look input turns the camera (least squares, ~2 s memory):
            // last frame's input against how far the camera actually turned
            float lam = expf(-dt / 2.f);
            if (!injectNow && fabsf(g_ctrlYPrev) > 0.01f && fabsf(rawY) < 25.f) { g_sxyY = g_sxyY * lam + g_ctrlYPrev * rawY;  g_sxxY = g_sxxY * lam + g_ctrlYPrev * g_ctrlYPrev; }
            if (fabsf(g_ctrlPPrev) > 0.01f && fabsf(rawP) < 25.f) { g_sxyP = g_sxyP * lam + g_ctrlPPrev * rawP;  g_sxxP = g_sxxP * lam + g_ctrlPPrev * g_ctrlPPrev; }
            if (inputActive) {                             // only your own look input gets smoothed
                if (g_feedFwd) {
                    // this frame's input is already known, so smooth it right away instead of one frame late
                    // (the late version leaves frame-to-frame mouse jitter in the picture)
                    float kY = g_sxxY > 1e-3f ? g_sxyY / g_sxxY : 0.f;
                    float kP = g_sxxP > 1e-3f ? g_sxyP / g_sxxP : 0.f;
                    dYaw   = std::clamp(kY * ctrlY, -30.f, 30.f);
                    dPitch = std::clamp(kP * ctrlP, -30.f, 30.f);
                } else { dYaw = rawY; dPitch = rawP; }
                if (injectOk) dYaw = 0.f;                  // yaw is smoothed through the input instead
            } else if (pinFP) {                            // no input: undo any slow drift while bobbing
                pinY = -rawY; pinP = -rawP;
            }
        }
    }
    g_ctrlYPrev = ctrlY; g_ctrlPPrev = ctrlP;

    float corrYaw = 0.f, corrPitch = 0.f;
    if (smoothActive) {
        float kk    = fx.smPct / 100.f;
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
    bool bobbing = g_bobAmp > 0.f || g_prevBobH != 0.f || g_prevBobP != 0.f;   // the bob needs fine steps, or it moves in stairs
    corrYaw   += (fx.bobH - g_prevBobH) + pinY;
    corrPitch += (fx.bobP - g_prevBobP) + pinP;
    g_prevBobH = fx.bobH; g_prevBobP = fx.bobP;

    float cY = corrYaw + g_carryYaw, cP = corrPitch + g_carryPitch;
    float eps = bobbing ? 0.002f : g_writeEps;
    bool wy = fabsf(cY) > eps, wp = fabsf(cP) > eps;   // only touch what is needed
    // The angle getters may contain the camera shake (sway). Writing "getter + correction" every frame would bake the shake into
    // the camera and make it drift (sway + head bob together). So when only we move the camera, continue from what we wrote last.
    g_wAge += dt;
    float curP  = N::RelPitch();
    float baseH = N::RelHeading();                                    // heading: always the real angle
    // pitch: follow the real angle only slowly (no jumps), so a shake contained in the getter is not baked into the camera
    float baseP = curP;
    if (!inputActive && g_wValidP && fabsf(curP - g_wP) < 3.0f) baseP = g_wP + (curP - g_wP) * std::min(1.f, dt / 0.8f);
    if (wy) { g_wH = Wrap180(baseH + cY);                            N::SetRelHeading(g_wH); g_wValidH = true; }
    if (wp) { g_wP = std::clamp(baseP + cP, -89.f, 89.f);            N::SetRelPitch(g_wP);   g_wValidP = true; }
    if (inputActive) g_wValidH = g_wValidP = false;                   // your input moves the camera: take the real angle next time
    g_expYaw   = wy ? Wrap180(yaw + cY) : yaw;
    g_expPitch = wp ? std::clamp(pitch + cP, -89.f, 89.f) : pitch;
    g_carryYaw   = wy ? 0.f : cY;
    g_carryPitch = wp ? 0.f : cP;
    g_havePrev = true;

    if (injectNow && smoothActive) {
        float kk    = fx.smPct / 100.f;
        float alpha = 1.f - expf(-dt / (powf(kk, 1.6f) * g_maxLagSec + 0.001f));
        float rawH = SrcVal(g_src);
        // probation: until this source has shown that it is NOT just an echo of our injected value, pass the real input
        // straight through (no smoothing). An echoing source is caught within a few frames and the mouse never goes dead.
        const bool probation = (g_hwCount < 8);
        if (probation) alpha = 1.f;
        // is the raw source really your hardware, or does it just return what we injected last frame?
        if (fabsf(g_vPrev1) > 0.02f) {
            float dd = fabsf(rawH - g_vPrev1);
            if (dd < 0.02f * fabsf(g_vPrev1)) ++g_fbCount; else if (dd > 0.1f * fabsf(g_vPrev1)) ++g_hwCount;
        }
        if (g_fbCount >= 6 && g_hwCount < 3) {                   // this source only echoes what we injected: try the next one
            g_sDead[g_src] = true;
            int pick = PickSource();
            g_fbCount = g_hwCount = 0; ResetSmoothing();
            if (pick >= 0) g_src = pick; else g_inpMode = 2;
            Log("raw source echoes our input; next source %d", pick);
            return;
        }
        if (g_inpMode == 3 && g_hwCount >= 6 && g_fbCount < 3) { g_inpMode = 1; Log("input smoothing: disabled-control read works"); }
        g_inS1 += (rawH - g_inS1) * alpha;
        g_inS2 += (g_inS1 - g_inS2) * alpha;
        const float inj = g_inS2;
        N::CtrlSet(1, inj);                                 // the game turns the camera with this next frame
        // does the game really turn the camera by what we inject? compare the camera movement with what we injected 1 / 2 frames ago
        if (g_havePrevYawInj) {
            float mv = Wrap180(yaw - g_prevYawInj);
            if (fabsf(mv) < 25.f) {
                if (fabsf(g_vPrev1) > 0.05f) { g_ixy1 += g_vPrev1 * mv; g_ixx1 += g_vPrev1 * g_vPrev1; }
                if (fabsf(g_vPrev2) > 0.05f) { g_ixy2 += g_vPrev2 * mv; g_ixx2 += g_vPrev2 * g_vPrev2; }
            }
        }
        g_prevYawInj = yaw; g_havePrevYawInj = true;
        g_vPrev2 = g_vPrev1; g_vPrev1 = inj;
        if ((g_ixx1 > 0.4f || g_ixx2 > 0.4f) && fabsf(kRefY) > 0.01f) {
            float r1 = (g_ixx1 > 0.05f) ? (g_ixy1 / g_ixx1) / kRefY : 0.f;
            float r2 = (g_ixx2 > 0.05f) ? (g_ixy2 / g_ixx2) / kRefY : 0.f;
            bool ok = (r1 > 0.5f && r1 < 1.6f) || (r2 > 0.5f && r2 < 1.6f);
            g_ixy1 = g_ixx1 = g_ixy2 = g_ixx2 = 0.f;
            Log("input smoothing check: src=%d ratio(1 frame)=%.2f ratio(2 frames)=%.2f -> %s", g_src, r1, r2, ok ? "ok" : "FAILED, using camera mode");
            if (!ok) { g_inpMode = 2; ResetSmoothing(); }   // the game ignores / doubles our input: back to the old smoothing
        }
    } else { g_inS1 = g_inS2 = 0.f; g_vPrev1 = g_vPrev2 = 0.f; g_havePrevYawInj = false; }
}

// ---------------------------------------------------------------- menu
static void DrawMenu() {
    if (!g_menu) return;
    const float x = 0.02f, y = 0.05f, w = 0.27f, rowH = 0.052f;
    float total = 0.045f + rowH * ROW_COUNT + 0.08f;
    N::DrawRect(x + w / 2, y + total / 2, w, total, 0, 0, 0, 170);
    N::Text("CAMERA OVERHAUL", x + 0.01f, y + 0.005f, 0.45f, 255, 255, 255);

    for (int row = 0; row < ROW_COUNT; ++row) {
        float ry = y + 0.045f + row * rowH;
        if (row == g_sel) N::DrawRect(x + w / 2, ry + 0.022f, w - 0.01f, rowH - 0.004f, 255, 255, 255, 40);
        char line[96];

        if (row == ROW_METHOD) {                                 // temporary test row
            N::Text("Smoothing method (test)", x + 0.01f, ry, 0.34f, 255, 220, 120);
            N::Text("change with Num4 / Num6", x + 0.01f, ry + 0.022f, 0.22f, 180, 180, 180);
            sprintf_s(line, "< %s >", kMethodNames[g_method]);
            N::Text(line, x + 0.17f, ry, 0.27f, 255, 255, 255);
            continue;
        }
        if (row == ROW_TYPE) {                                   // selector row
            N::Text("Sway Type", x + 0.01f, ry, 0.34f, 255, 220, 120);
            N::Text("change with Num4 / Num6", x + 0.01f, ry + 0.022f, 0.22f, 180, 180, 180);
            sprintf_s(line, "< %s >", g_swayType);
            N::Text(line, x + 0.13f, ry, 0.27f, 255, 255, 255);
            continue;
        }
        int i = kRowFx[row];
        int r = g_fx[i].on ? 120 : 160, g = g_fx[i].on ? 255 : 160, b = g_fx[i].on ? 120 : 160;
        sprintf_s(line, "%s  %s", kName[i], g_fx[i].on ? "ON" : "OFF");
        N::Text(line, x + 0.01f, ry, 0.34f, r, g, b);
        N::Text(kScope[i], x + 0.01f, ry + 0.022f, 0.22f, 180, 180, 180);

        float bx = x + 0.16f, bw = 0.075f;
        N::DrawRect(bx + bw / 2, ry + 0.014f, bw, 0.012f, 60, 60, 60, 220);
        float fw = bw * g_fx[i].pct / 100.f;
        if (fw > 0.f) N::DrawRect(bx + fw / 2, ry + 0.014f, fw, 0.012f, 80, 200, 255, 230);
        sprintf_s(line, "%d%%", g_fx[i].pct);
        N::Text(line, bx + bw + 0.006f, ry, 0.30f, 255, 255, 255);
    }
    float fy = y + 0.045f + rowH * ROW_COUNT + 0.005f;
    N::Text("Num8/2 select   Num4/6 change   Num+/- 1%", x + 0.01f, fy, 0.22f, 200, 200, 200);
    N::Text(GetTickCount() < g_savedMsgUntil ? "Saved to ini" : "Num5 on/off   Num0 save   F10 close",
            x + 0.01f, fy + 0.02f, 0.22f, 200, 200, 200);
    char st[96];
    if (!g_inputSmoothing)                     strcpy_s(st, "Smoothing: camera mode (old)");
    else if (g_inpMode == 1 || g_inpMode == 3) sprintf_s(st, "Smoothing: input mode (keeps blur), source %d", g_src);
    else if (g_inpMode == 2)                   strcpy_s(st, "Smoothing: camera mode (input mode unavailable)");
    else                                       sprintf_s(st, "Smoothing: testing input source - move the mouse (%d/40)", g_valN);
    N::Text(st, x + 0.01f, fy + 0.04f, 0.22f, 255, 220, 120);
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
