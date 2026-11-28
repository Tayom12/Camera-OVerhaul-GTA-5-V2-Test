// Camera Overhaul - GTA V (Script Hook V)
//
// Works WITH the game's own camera (never replaces it), so Extended Camera Settings,
// first person, vehicle cameras and character switching keep working normally.
//
//  - Smoothing : left/right camera smoothing, on foot + in vehicles, 1st + 3rd person
//  - Sway      : slow sway using the game's own camera shake, on foot + in vehicles
//  - Bobbing   : 1st person, on foot only
// Menu: F10. Numpad: 8/2 select, 4/6 intensity -/+5, -/+ (num) +/-1, 5 on/off,
//                    1/3 change sway type, 0 save.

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

    inline BOOL   PlayerDead(Player p)  { return PLAYER::IS_PLAYER_DEAD(p); }
    inline BOOL   Cutscene()            { return CUTSCENE::IS_CUTSCENE_ACTIVE(); }
    inline BOOL   SwitchActive()        { return STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS(); }
    inline Vehicle VehicleOf(Ped p)     { return PED::GET_VEHICLE_PED_IS_IN(p, FALSE); }

    inline BOOL  CamRendering()         { return CAM::IS_GAMEPLAY_CAM_RENDERING(); }
    inline int   PedCamView()           { return CAM::GET_FOLLOW_PED_CAM_VIEW_MODE(); }
    inline int   VehCamView()           { return CAM::GET_FOLLOW_VEHICLE_CAM_VIEW_MODE(); }
    inline Vector3 CamRot()             { return CAM::GET_GAMEPLAY_CAM_ROT(2); }
    inline float RelHeading()           { return CAM::GET_GAMEPLAY_CAM_RELATIVE_HEADING(); }
    inline float RelPitch()             { return CAM::GET_GAMEPLAY_CAM_RELATIVE_PITCH(); }
    inline void  SetRelHeading(float h) { CAM::SET_GAMEPLAY_CAM_RELATIVE_HEADING(h); }
    inline void  SetRelPitch(float p)   { CAM::SET_GAMEPLAY_CAM_RELATIVE_PITCH(p, 1.0f); }
    inline void  ShakeStart(char* t, float a) { CAM::SHAKE_GAMEPLAY_CAM(t, a); }
    inline void  ShakeAmp(float a)      { CAM::SET_GAMEPLAY_CAM_SHAKE_AMPLITUDE(a); }
    inline void  ShakeStop()            { CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE); }
    inline BOOL  IsShaking()            { return CAM::IS_GAMEPLAY_CAM_SHAKING(); }
    inline float CtrlNorm(int control)  { return invoke<float>(0xEC3C9B8D5327B563ULL, 0, control); }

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
static Effect  g_fx[FX_COUNT] = { {true, 40}, {true, 50}, {true, 40} };
static const char* kSection[FX_COUNT] = { "Smoothing", "Sway", "HeadBobbing" };
static const char* kName[FX_COUNT]    = { "Camera Smoothing", "Camera Sway", "Head Bobbing" };
static const char* kScope[FX_COUNT]   = { "1st+3rd, foot+vehicle", "1st+3rd, foot+vehicle", "1st person, foot" };

// game shake types that can be used for the sway (change live with Num1 / Num3)
static const char* kShakeTypes[] = { "DRUNK_SHAKE", "FAMILY5_DRUG_TRIP_SHAKE",
                                     "ROAD_VIBRATION_SHAKE", "HAND_SHAKE" };
static const int kShakeCount = (int)(sizeof(kShakeTypes) / sizeof(kShakeTypes[0]));

static int   g_menuKey      = VK_F10;
static float g_maxLagSec    = 0.30f;   // smoothing time constant per stage at 100% (2 stages)
static int   g_smoothPitch  = 0;       // 1 = also smooth up/down (can make the camera drift)
static char  g_swayType[48] = "DRUNK_SHAKE";
static bool  g_swayTypeChanged = false;
static float g_swayMaxAmp   = 2.00f;   // sway shake amplitude at 100%
static float g_bobPitchDeg  = 0.00f;   // vertical bob (0 = off, can make the camera drift)
static float g_bobHeadDeg   = 1.00f;   // left/right bob at 100%
static int   g_smoothSprint = 0;       // 1 = keep smoothing while sprinting in third person (may move the camera)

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
    GetPrivateProfileStringA("Sway", "ShakeType", "DRUNK_SHAKE", g_swayType, 48, g_iniPath);
    bool known = false;
    for (int i = 0; i < kShakeCount; ++i) if (strcmp(g_swayType, kShakeTypes[i]) == 0) known = true;
    if (!known) strcpy_s(g_swayType, "DRUNK_SHAKE");
    auto f = [](const char* k, float d) {
        char buf[32], def[32]; sprintf_s(def, "%.4f", d);
        GetPrivateProfileStringA("Tuning", k, def, buf, 32, g_iniPath);
        return (float)atof(buf);
    };
    g_maxLagSec   = f("SmoothingMaxLagSeconds", g_maxLagSec);
    g_smoothPitch = GetPrivateProfileIntA("Tuning", "SmoothPitch", 0, g_iniPath);
    g_smoothSprint = GetPrivateProfileIntA("Tuning", "SmoothWhileSprinting", 0, g_iniPath);
    g_swayMaxAmp  = f("SwayMaxAmplitude", g_swayMaxAmp);
    g_bobPitchDeg = f("BobPitchDegrees", g_bobPitchDeg);
    g_bobHeadDeg  = f("BobHeadingDegrees", g_bobHeadDeg);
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
    case VK_NUMPAD0: if (!wasDown) SaveIni(); break;
    }
}

// ---------------------------------------------------------------- effects
static const float PI2 = 6.2831853f;
static float Wrap180(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }

// smoothing state
static bool  g_havePrev = false;
static float g_expYaw, g_expPitch;          // camera rotation we expect next frame
static float g_holdYaw, g_holdPitch;        // input withheld by smoothing, stage 1
static float g_hold2Yaw, g_hold2Pitch;      // stage 2 (heavy feel)
static float g_carryYaw, g_carryPitch;      // tiny corrections not yet written
static float g_cooldown = 0.f;              // seconds during which we leave the camera alone
// bobbing state
static float g_bobPhase, g_bobAmp, g_prevBobP, g_prevBobH;
// sway state
static float g_swayAmp;
static bool  g_shaking = false;
// view / movement state (to detect camera transitions)
static bool  g_stateInit = false, g_prevFp = false, g_prevVeh = false, g_prevSprint = false;
static Ped   g_lastPed = 0;
static float g_lookTimer = 0.f;             // keeps "player is looking" true for a moment after input stops
static float g_shakeCheck = 0.f;            // timer for re-starting a shake the game cleared

static void StopSway() { if (g_shaking) { N::ShakeStop(); g_shaking = false; } g_swayAmp = 0.f; }

static void ResetSmoothing() {
    g_havePrev = false;
    g_holdYaw = g_holdPitch = g_hold2Yaw = g_hold2Pitch = 0.f;
    g_carryYaw = g_carryPitch = 0.f;
}

static void ResetAll() {
    ResetSmoothing();
    g_prevBobP = g_prevBobH = 0.f;
    g_bobAmp = 0.f;
    StopSway();
    g_cooldown = 0.f;
    g_stateInit = false;
}

static void Update() {
    float dt = std::min(N::FrameTime(), 0.1f);
    if (dt <= 0.f) return;

    Player pl  = N::PlayerId();
    Ped    ped = N::PlayerPed();

    // cutscenes, character switching, death, pause, other cameras: do nothing at all
    if (N::PauseMenu() || N::Cutscene() || N::SwitchActive() || N::PlayerDead(pl) || !N::CamRendering()) {
        ResetAll(); g_lastPed = 0; return;
    }
    if (ped != g_lastPed) {                       // new character / respawn
        ResetAll(); g_lastPed = ped; g_cooldown = 2.0f;
        return;
    }

    bool inVeh   = N::InVehicle(ped) != 0;
    bool ragdoll = N::Ragdoll(ped) != 0;
    bool fp      = inVeh ? (N::VehCamView() == 4) : (N::PedCamView() == 4);
    bool aiming  = N::FreeAiming(pl) != 0;
    Entity ent   = inVeh ? (Entity)N::VehicleOf(ped) : (Entity)ped;
    float speed  = N::Speed(ent ? ent : (Entity)ped);
    float sf     = std::clamp(speed / (inVeh ? 28.f : 6.5f), 0.f, 1.f);   // 0 idle .. 1 fast

    // player look input (mouse or stick) and sprint button
    bool lookNow = fabsf(N::CtrlNorm(1)) > 0.0001f || fabsf(N::CtrlNorm(2)) > 0.0001f;
    if (lookNow) g_lookTimer = 0.12f; else if (g_lookTimer > 0.f) g_lookTimer -= dt;
    bool inputActive = lookNow || g_lookTimer > 0.f;
    bool sprintTP    = N::CtrlNorm(21) > 0.5f && !inVeh && !fp;   // sprinting in third person on foot

    // leave the camera alone while the game transitions (view change, vehicle in/out, sprint start/stop)
    if (g_stateInit) {
        if (fp != g_prevFp || inVeh != g_prevVeh) { ResetSmoothing(); g_cooldown = 1.2f; }
        else if (sprintTP != g_prevSprint)        { ResetSmoothing(); g_cooldown = std::max(g_cooldown, 1.5f); }
    }
    g_prevFp = fp; g_prevVeh = inVeh; g_prevSprint = sprintTP; g_stateInit = true;
    if (g_cooldown > 0.f) g_cooldown -= dt;

    // ---- sway: the game's own slow wobble shake (on foot + in vehicles, 1st + 3rd) ----
    const Effect& sw = g_fx[FX_SWAY];
    if (g_shaking && g_swayTypeChanged) { N::ShakeStop(); g_shaking = false; }
    g_swayTypeChanged = false;
    g_shakeCheck += dt;
    if (g_shaking && g_shakeCheck > 0.3f) {                // the game clears shakes on view changes: start again
        g_shakeCheck = 0.f;
        if (!N::IsShaking()) g_shaking = false;
    }
    if (sw.on && sw.pct > 0 && !ragdoll) {
        g_swayAmp += ((0.7f + 0.3f * sf) - g_swayAmp) * std::min(1.f, dt * 3.f);
        float amp = (sw.pct / 100.f) * g_swayMaxAmp * g_swayAmp;
        if (!g_shaking) { N::ShakeStart(g_swayType, amp); g_shaking = true; g_shakeCheck = 0.f; }
        N::ShakeAmp(amp);
    } else StopSway();

    // ---- head bobbing value (1st person, on foot) ----
    const Effect& bo = g_fx[FX_BOB];
    bool bobWant = bo.on && bo.pct > 0 && !inVeh && fp && !ragdoll &&
                   !N::Falling(ped) && !aiming;
    g_bobAmp += ((bobWant ? sf : 0.f) - g_bobAmp) * std::min(1.f, dt * 8.f);
    if (g_bobAmp < 0.002f) g_bobAmp = 0.f;
    g_bobPhase += dt * (1.4f + 1.4f * sf) * PI2;
    if (g_bobPhase > PI2) g_bobPhase -= PI2;
    float k    = bo.pct / 100.f;
    float bobP = sinf(2.f * g_bobPhase) * g_bobPitchDeg * k * g_bobAmp;
    float bobH = sinf(g_bobPhase)       * g_bobHeadDeg  * k * g_bobAmp;

    // no camera writes during transitions, or while sprinting in third person
    if (g_cooldown > 0.f || (sprintTP && !g_smoothSprint)) { ResetSmoothing(); return; }

    // ---- smoothing (+ bobbing) as a rotation correction ----
    const Effect& sm = g_fx[FX_SMOOTH];
    bool smoothActive = sm.on && sm.pct > 0 && !aiming && !ragdoll;

    Vector3 rot = N::CamRot();
    float yaw = rot.z, pitch = rot.x;
    bool pinFP = fp && !inVeh && g_bobAmp > 0.f;           // first person on foot: the camera only moves with your input

    float dYaw = 0.f, dPitch = 0.f, pinCorr = 0.f;
    if (g_havePrev) {
        float rawY = Wrap180(yaw - g_expYaw), rawP = pitch - g_expPitch;
        if (fabsf(rawY) > 30.f || fabsf(rawP) > 30.f) {    // look-behind / cut / teleport: don't touch
            ResetSmoothing(); g_cooldown = std::max(g_cooldown, 0.5f);
            smoothActive = false;
        } else if (inputActive) {                          // only your own look input gets smoothed
            dYaw = rawY; dPitch = rawP;
        } else if (pinFP) {                                // no input: undo any slow sideways drift while bobbing
            pinCorr = -rawY;
        }
    }

    float corrYaw = 0.f, corrPitch = 0.f;
    if (smoothActive) {
        float kk    = sm.pct / 100.f;
        float tau   = powf(kk, 1.6f) * g_maxLagSec + 0.001f;
        float alpha = 1.f - expf(-dt / tau);
        float inP   = g_smoothPitch ? dPitch : 0.f;
        g_holdYaw += dYaw; g_holdPitch += inP;
        float r1Y = g_holdYaw * alpha, r1P = g_holdPitch * alpha;
        g_holdYaw -= r1Y; g_holdPitch -= r1P;
        g_hold2Yaw += r1Y; g_hold2Pitch += r1P;
        float r2Y = g_hold2Yaw * alpha, r2P = g_hold2Pitch * alpha;
        g_hold2Yaw -= r2Y; g_hold2Pitch -= r2P;
        corrYaw = r2Y - dYaw; corrPitch = r2P - inP;
    } else {                                               // smoothing off: release anything withheld
        corrYaw = g_holdYaw + g_hold2Yaw; corrPitch = g_holdPitch + g_hold2Pitch;
        g_holdYaw = g_holdPitch = g_hold2Yaw = g_hold2Pitch = 0.f;
    }
    corrYaw   += (bobH - g_prevBobH) + pinCorr;
    corrPitch += bobP - g_prevBobP;
    g_prevBobH = bobH; g_prevBobP = bobP;

    float cY = corrYaw + g_carryYaw, cP = corrPitch + g_carryPitch;
    bool wy = fabsf(cY) > 0.002f, wp = fabsf(cP) > 0.002f;   // only touch what is needed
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
    const float x = 0.02f, y = 0.05f, w = 0.27f, rowH = 0.052f;
    N::DrawRect(x + w / 2, y + 0.13f, w, 0.26f, 0, 0, 0, 170);
    N::Text("CAMERA OVERHAUL", x + 0.01f, y + 0.005f, 0.45f, 255, 255, 255);

    for (int i = 0; i < FX_COUNT; ++i) {
        float ry = y + 0.045f + i * rowH;
        bool sel = (i == g_sel);
        if (sel) N::DrawRect(x + w / 2, ry + 0.022f, w - 0.01f, rowH - 0.004f, 255, 255, 255, 40);

        int r = g_fx[i].on ? 120 : 160, g = g_fx[i].on ? 255 : 160, b = g_fx[i].on ? 120 : 160;
        char line[96];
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
    char tline[96];
    sprintf_s(tline, "Sway type: %s  (Num1/Num3)", g_swayType);
    N::Text(tline, x + 0.01f, y + 0.20f, 0.25f, 255, 220, 120);
    N::Text("Num8/2 select   Num4/6 -/+5%   Num+/- 1%", x + 0.01f, y + 0.222f, 0.22f, 200, 200, 200);
    N::Text(GetTickCount() < g_savedMsgUntil ? "Saved to ini" : "Num5 on/off   Num0 save   F10 close",
            x + 0.01f, y + 0.240f, 0.22f, 200, 200, 200);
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
