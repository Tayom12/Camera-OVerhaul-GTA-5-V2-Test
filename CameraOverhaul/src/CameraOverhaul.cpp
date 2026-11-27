// Camera Overhaul - GTA V (Script Hook V)
//  - Smoothing : 1st + 3rd person, on foot + in vehicles
//  - Sway      : 1st + 3rd person, on foot only (slow smooth drifting)
//  - Bobbing   : 1st person, on foot only
// Menu: F10. Numpad: 8/2 select, 4/6 intensity -/+5, -/+ (num) +/-1, 5 on/off, 0 save.
// Natives are called by hash through invoke<>, so only the SHV SDK's
// main.h / natives.h / types.h are needed (works with any SDK version).

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "natives.h"
#include "main.h"

// ---------------------------------------------------------------- natives
namespace N {
    inline Ped   PlayerPed()            { return invoke<Ped>(0xD80958FC74E988A6ULL); }
    inline Player PlayerId()            { return invoke<Player>(0x4F8644AF03D0E0D6ULL); }
    inline float FrameTime()            { return invoke<float>(0x15C40837039FFAF7ULL); }
    inline BOOL  PauseMenu()            { return invoke<BOOL>(0xB0034A223497FFCBULL); }
    inline BOOL  CamRendering()         { return invoke<BOOL>(0x39B5D1B10383F0C8ULL); }
    inline BOOL  InVehicle(Ped p)       { return invoke<BOOL>(0x997ABD671D25CA0BULL, p, 0); }
    inline BOOL  Ragdoll(Ped p)         { return invoke<BOOL>(0x47E4E977581C5B55ULL, p); }
    inline BOOL  Falling(Ped p)         { return invoke<BOOL>(0xFB92A102F1C4DFA3ULL, p); }
    inline BOOL  FreeAiming(Player p)   { return invoke<BOOL>(0x2E397FD2ECD37C87ULL, p); }
    inline float Speed(Entity e)        { return invoke<float>(0xD5037BA82E12416FULL, e); }
    inline int   PedCamView()           { return invoke<int>(0x8D4D46230B2C353AULL); }
    inline int   VehCamView()           { return invoke<int>(0xA4FF579AC0E3AAAEULL); }
    inline Vector3 CamRot()             { return invoke<Vector3>(0x837765A25378F0BBULL, 2); }
    inline float RelHeading()           { return invoke<float>(0x743607648ADD4587ULL); }
    inline float RelPitch()             { return invoke<float>(0x3A6867B4845BEDA2ULL); }
    inline void  SetRelHeading(float h) { invoke<void>(0xB4EC2312F4E5B1F1ULL, h); }
    inline void  SetRelPitch(float p)   { invoke<void>(0x6D0858B8EDFD87B8ULL, p, 1.0f); }
    inline void  ShakeCam(const char* t, float a) { invoke<void>(0xFD55E49555E017CFULL, t, a); }
    inline void  ShakeAmp(float a)      { invoke<void>(0xA87E00932DB4D85DULL, a); }
    inline void  StopShake(BOOL now)    { invoke<void>(0x0EF93E9F3D08C178ULL, now); }
    inline void  DrawRect(float x, float y, float w, float h, int r, int g, int b, int a)
                                        { invoke<void>(0x3A618A217E5154F0ULL, x, y, w, h, r, g, b, a); }
    inline void  Text(const char* s, float x, float y, float scale, int r, int g, int b, int a = 255) {
        invoke<void>(0x66E0276CC5F6B9DAULL, 0);                  // font
        invoke<void>(0x07C837F9A01C34C9ULL, 0.0f, scale);        // scale
        invoke<void>(0xBE6B23FFA53FB442ULL, r, g, b, a);         // colour
        invoke<void>(0x2513DFB0FB8400FEULL);                     // outline
        invoke<void>(0x25FBB336DF1804CBULL, "STRING");           // begin text command
        invoke<void>(0x6C188BE134E074AAULL, s);                  // add substring
        invoke<void>(0xCD015E5BB0D96A57ULL, x, y, 0);            // end text command
    }
}

// ---------------------------------------------------------------- settings
enum { FX_SMOOTH = 0, FX_SWAY = 1, FX_BOB = 2, FX_COUNT = 3 };
struct Effect { bool on; int pct; };

static HMODULE g_module;
static char    g_iniPath[MAX_PATH];
static Effect  g_fx[FX_COUNT] = { {true, 50}, {true, 30}, {true, 50} };
static const char* kSection[FX_COUNT] = { "Smoothing", "Sway", "HeadBobbing" };
static const char* kName[FX_COUNT]    = { "Camera Smoothing", "Camera Sway", "Head Bobbing" };
static const char* kScope[FX_COUNT]   = { "1st+3rd, foot+vehicle", "1st+3rd, foot", "1st person, foot" };

static int   g_menuKey      = VK_F10;
static float g_maxLagSec    = 0.60f;   // per-stage smoothing time constant at 100% (2 stages)
static float g_swayYawDeg   = 0.90f;   // sway left/right size in degrees at 100%
static float g_swayPitchDeg = 0.55f;   // sway up/down size in degrees at 100%
static float g_bobPitchDeg  = 0.45f;   // bobbing pitch amplitude at 100%
static float g_bobHeadDeg   = 0.30f;   // bobbing heading amplitude at 100%
static int   g_invHeading   = 0;       // flip if smoothing doubles mouse movement
static int   g_invPitch     = 0;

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
    auto f = [](const char* k, float d) {
        char buf[32], def[32]; sprintf_s(def, "%.3f", d);
        GetPrivateProfileStringA("Tuning", k, def, buf, 32, g_iniPath);
        return (float)atof(buf);
    };
    g_maxLagSec   = f("SmoothingMaxLagSeconds", g_maxLagSec);
    g_swayYawDeg   = f("SwayYawDegrees", g_swayYawDeg);
    g_swayPitchDeg = f("SwayPitchDegrees", g_swayPitchDeg);
    g_bobPitchDeg = f("BobPitchDegrees", g_bobPitchDeg);
    g_bobHeadDeg  = f("BobHeadingDegrees", g_bobHeadDeg);
    g_invHeading  = GetPrivateProfileIntA("Tuning", "InvertHeadingCorrection", 0, g_iniPath);
    g_invPitch    = GetPrivateProfileIntA("Tuning", "InvertPitchCorrection", 0, g_iniPath);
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
    g_savedMsgUntil = GetTickCount() + 2000;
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
    case VK_NUMPAD6: e.pct = std::min(100, e.pct + 5); break;   // hold to repeat
    case VK_NUMPAD4: e.pct = std::max(0,   e.pct - 5); break;
    case VK_ADD:      e.pct = std::min(100, e.pct + 1); break;
    case VK_SUBTRACT: e.pct = std::max(0,   e.pct - 1); break;
    case VK_NUMPAD5: if (!wasDown) e.on = !e.on; break;
    case VK_NUMPAD0: if (!wasDown) SaveIni(); break;
    }
}

// ---------------------------------------------------------------- effects
static const float PI2 = 6.2831853f;
static float Wrap180(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }

static bool  g_havePrev = false;
static float g_expYaw, g_expPitch;          // camera rotation we expect next frame
static float g_holdYaw, g_holdPitch;        // input withheld by smoothing, stage 1
static float g_hold2Yaw, g_hold2Pitch;      // stage 2 (makes the camera heavy / inertial)
static float g_bobPhase, g_bobAmp, g_prevBobP, g_prevBobH;
static float g_swayPhase1, g_swayPhase2, g_swayAmp, g_prevSwayY, g_prevSwayP;

static void ResetState() {
    g_havePrev = false;
    g_holdYaw = g_holdPitch = g_hold2Yaw = g_hold2Pitch = 0.f;
    g_prevBobP = g_prevBobH = 0.f;
    g_bobAmp = 0.f;
    g_swayAmp = 0.f; g_prevSwayY = g_prevSwayP = 0.f;
}

static void Update() {
    float dt = std::min(N::FrameTime(), 0.1f);
    if (dt <= 0.f) return;

    if (!N::CamRendering() || N::PauseMenu()) { ResetState(); return; }

    Ped ped = N::PlayerPed();
    bool inVeh   = N::InVehicle(ped) != 0;
    bool ragdoll = N::Ragdoll(ped) != 0;
    bool fp      = inVeh ? (N::VehCamView() == 4) : (N::PedCamView() == 4);
    float speed  = N::Speed(ped);
    float sf     = std::clamp(speed / 6.5f, 0.f, 1.f);   // 0 idle .. 1 sprint

    // ---- sway (on foot, 1st + 3rd): slow, smooth, organic drift ----
    const Effect& sw = g_fx[FX_SWAY];
    bool swayWant = sw.on && sw.pct > 0 && !inVeh && !ragdoll;
    g_swayAmp += ((swayWant ? (0.45f + 0.55f * sf) : 0.f) - g_swayAmp) * std::min(1.f, dt * 4.f);
    g_swayPhase1 = fmodf(g_swayPhase1 + dt * PI2 * (0.30f + 0.25f * sf), PI2 * 100.f);
    g_swayPhase2 = fmodf(g_swayPhase2 + dt * PI2 * (0.47f + 0.35f * sf), PI2 * 100.f);
    float sk    = sw.pct / 100.f;
    float swayY = (sinf(g_swayPhase1) * 0.6f + sinf(g_swayPhase2 * 0.53f + 1.3f) * 0.4f) * g_swayYawDeg   * sk * g_swayAmp;
    float swayP = (sinf(g_swayPhase1 * 0.8f + 0.7f) * 0.6f + sinf(g_swayPhase2 * 0.37f) * 0.4f) * g_swayPitchDeg * sk * g_swayAmp;

    // ---- head bobbing value (1st person, on foot) ----
    const Effect& bo = g_fx[FX_BOB];
    bool bobWant = bo.on && bo.pct > 0 && !inVeh && fp && !ragdoll &&
                   !N::Falling(ped) && !N::FreeAiming(N::PlayerId());
    g_bobAmp += ((bobWant ? sf : 0.f) - g_bobAmp) * std::min(1.f, dt * 8.f);
    g_bobPhase += dt * (1.4f + 1.4f * sf) * PI2;
    if (g_bobPhase > PI2) g_bobPhase -= PI2;
    float k    = bo.pct / 100.f;
    float bobP = sinf(2.f * g_bobPhase) * g_bobPitchDeg * k * g_bobAmp;
    float bobH = sinf(g_bobPhase)       * g_bobHeadDeg  * k * g_bobAmp;

    // ---- smoothing + bobbing as a rotation correction ----
    Vector3 rot = N::CamRot();
    float yaw = rot.z, pitch = rot.x;

    float dYaw = 0.f, dPitch = 0.f;                       // player input this frame
    if (g_havePrev) {
        dYaw = Wrap180(yaw - g_expYaw);
        dPitch = pitch - g_expPitch;
        if (fabsf(dYaw) > 45.f || fabsf(dPitch) > 45.f) {  // cut / teleport / scripted move
            g_holdYaw = g_holdPitch = g_hold2Yaw = g_hold2Pitch = 0.f; dYaw = dPitch = 0.f;
        }
    }

    float corrYaw, corrPitch;
    const Effect& sm = g_fx[FX_SMOOTH];
    if (sm.on && sm.pct > 0) {
        // Two cascaded low-pass stages = very smooth, heavy camera (ease-in and ease-out).
        // Intensity curve is slightly exponential so the top end feels really weighty.
        float k     = sm.pct / 100.f;
        float tau   = (0.6f * k + 0.4f * k * k) * g_maxLagSec + 0.001f;
        float alpha = 1.f - expf(-dt / tau);
        g_holdYaw += dYaw; g_holdPitch += dPitch;
        float r1Y = g_holdYaw * alpha, r1P = g_holdPitch * alpha;       // stage 1 output
        g_holdYaw -= r1Y; g_holdPitch -= r1P;
        g_hold2Yaw += r1Y; g_hold2Pitch += r1P;
        float r2Y = g_hold2Yaw * alpha, r2P = g_hold2Pitch * alpha;     // stage 2 output
        g_hold2Yaw -= r2Y; g_hold2Pitch -= r2P;
        corrYaw = r2Y - dYaw; corrPitch = r2P - dPitch;
    } else {                                              // flush anything still withheld
        corrYaw = g_holdYaw + g_hold2Yaw; corrPitch = g_holdPitch + g_hold2Pitch;
        g_holdYaw = g_holdPitch = g_hold2Yaw = g_hold2Pitch = 0.f;
    }
    corrYaw   += bobH - g_prevBobH;
    corrPitch += bobP - g_prevBobP;
    corrYaw   += swayY - g_prevSwayY;
    corrPitch += swayP - g_prevSwayP;
    g_prevBobH = bobH; g_prevBobP = bobP;
    g_prevSwayY = swayY; g_prevSwayP = swayP;

    if (g_invHeading) corrYaw = -corrYaw;
    float applyYaw = g_invHeading ? -corrYaw : corrYaw;   // un-invert for expected rotation below
    float applyPitchSign = g_invPitch ? -1.f : 1.f;

    if (fabsf(corrYaw) > 1e-5f || fabsf(corrPitch) > 1e-5f) {
        N::SetRelHeading(Wrap180(N::RelHeading() + corrYaw));
        N::SetRelPitch(std::clamp(N::RelPitch() + corrPitch * applyPitchSign, -89.f, 89.f));
    }
    g_expYaw   = Wrap180(yaw + applyYaw);
    g_expPitch = std::clamp(pitch + corrPitch, -89.f, 89.f);
    g_havePrev = true;
}

// ---------------------------------------------------------------- menu
static void DrawMenu() {
    if (!g_menu) return;
    const float x = 0.02f, y = 0.05f, w = 0.27f, rowH = 0.052f;
    N::DrawRect(x + w / 2, y + 0.115f, w, 0.23f, 0, 0, 0, 170);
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

        // intensity bar
        float bx = x + 0.16f, bw = 0.075f;
        N::DrawRect(bx + bw / 2, ry + 0.014f, bw, 0.012f, 60, 60, 60, 220);
        float fw = bw * g_fx[i].pct / 100.f;
        if (fw > 0.f) N::DrawRect(bx + fw / 2, ry + 0.014f, fw, 0.012f, 80, 200, 255, 230);
        sprintf_s(line, "%d%%", g_fx[i].pct);
        N::Text(line, bx + bw + 0.006f, ry, 0.30f, 255, 255, 255);
    }
    N::Text("Num8/2 select   Num4/6 -/+5%   Num+/- 1%", x + 0.01f, y + 0.20f, 0.22f, 200, 200, 200);
    N::Text(GetTickCount() < g_savedMsgUntil ? "Saved to ini" : "Num5 on/off   Num0 save   F10 close",
            x + 0.01f, y + 0.218f, 0.22f, 200, 200, 200);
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
