// Camera Overhaul - GTA V (Script Hook V)
//
// How it works: a script camera copies the normal gameplay camera every frame
// (position, rotation, FOV) and the effects are added on top of that copy.
// The game's own camera is never written to, so it can't drift, fight you,
// or lose its sprint / view transitions.
//
//  - Smoothing : 1st + 3rd person, on foot + in vehicles
//  - Sway      : 1st + 3rd person, on foot + in vehicles (left/right + up/down only, no tilt)
//  - Bobbing   : 1st person, on foot only
// Menu: F10. Numpad: 8/2 select, 4/6 intensity -/+5, -/+ (num) +/-1, 5 on/off, 0 save.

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
    inline Vehicle VehicleOf(Ped p)     { return PED::GET_VEHICLE_PED_IS_IN(p, FALSE); }
    inline Vector3 Coords(Entity e)     { return ENTITY::GET_ENTITY_COORDS(e, TRUE); }

    inline BOOL   GameplayCamRendering(){ return CAM::IS_GAMEPLAY_CAM_RENDERING(); }
    inline Cam    RenderingCam()        { return CAM::GET_RENDERING_CAM(); }
    inline int    PedCamView()          { return CAM::GET_FOLLOW_PED_CAM_VIEW_MODE(); }
    inline int    VehCamView()          { return CAM::GET_FOLLOW_VEHICLE_CAM_VIEW_MODE(); }
    inline Vector3 CamPos()             { return CAM::GET_GAMEPLAY_CAM_COORD(); }
    inline Vector3 CamRot()             { return CAM::GET_GAMEPLAY_CAM_ROT(2); }
    inline float  CamFov()              { return CAM::GET_GAMEPLAY_CAM_FOV(); }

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

static int   g_menuKey      = VK_F10;
static float g_maxLagSec    = 0.30f;   // smoothing time constant per stage at 100% (2 stages)
static float g_swayYawDeg   = 2.20f;   // sway left/right size at 100%
static float g_swayPitchDeg = 1.40f;   // sway up/down size at 100%
static float g_bobPitchDeg  = 0.50f;
static float g_bobHeadDeg   = 0.35f;
static float g_bobVertM     = 0.020f;  // head moves up/down this many metres at 100%
static int   g_fpScriptCam  = 1;       // 0 = leave first person completely untouched
static float g_nearClipFP   = 0.05f;
static float g_farClip      = 3000.f;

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
        char buf[32], def[32]; sprintf_s(def, "%.4f", d);
        GetPrivateProfileStringA("Tuning", k, def, buf, 32, g_iniPath);
        return (float)atof(buf);
    };
    g_maxLagSec    = f("SmoothingMaxLagSeconds", g_maxLagSec);
    g_swayYawDeg   = f("SwayYawDegrees", g_swayYawDeg);
    g_swayPitchDeg = f("SwayPitchDegrees", g_swayPitchDeg);
    g_bobPitchDeg  = f("BobPitchDegrees", g_bobPitchDeg);
    g_bobHeadDeg   = f("BobHeadingDegrees", g_bobHeadDeg);
    g_bobVertM     = f("BobVerticalMeters", g_bobVertM);
    g_nearClipFP   = f("ScriptCamNearClipFirstPerson", g_nearClipFP);
    g_farClip      = f("ScriptCamFarClip", g_farClip);
    g_fpScriptCam  = GetPrivateProfileIntA("Tuning", "FirstPersonEffects", 1, g_iniPath);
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
    case VK_NUMPAD6: e.pct = std::min(100, e.pct + 5); break;
    case VK_NUMPAD4: e.pct = std::max(0,   e.pct - 5); break;
    case VK_ADD:      e.pct = std::min(100, e.pct + 1); break;
    case VK_SUBTRACT: e.pct = std::max(0,   e.pct - 1); break;
    case VK_NUMPAD5: if (!wasDown) e.on = !e.on; break;
    case VK_NUMPAD0: if (!wasDown) SaveIni(); break;
    }
}

// ---------------------------------------------------------------- math
static const float PI2  = 6.2831853f;
static const float DEG  = 0.017453293f;
static float Wrap180(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }

struct V3 { float x, y, z; };
static V3 RotZ(V3 v, float deg) { float c = cosf(deg * DEG), s = sinf(deg * DEG); return { v.x * c - v.y * s, v.x * s + v.y * c, v.z }; }
static V3 RotX(V3 v, float deg) { float c = cosf(deg * DEG), s = sinf(deg * DEG); return { v.x, v.y * c - v.z * s, v.y * s + v.z * c }; }

// ---------------------------------------------------------------- effects
static Cam   g_cam = 0;
static bool  g_camOn = false;

static bool  g_have = false;                 // filter initialised
static float g_a1Yaw, g_a1Pitch, g_a2Yaw, g_a2Pitch;   // two smoothing stages
static float g_prevTYaw, g_prevTPitch; static V3 g_prevTPos;
static float g_bobPhase, g_bobAmp;
static float g_swayPhase1, g_swayPhase2, g_swayAmp;
static float g_aimBlend = 0.f;               // 0 = normal, 1 = aiming (effects fully faded)

static void ReleaseCam() {
    if (g_camOn) {
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE);
        CAM::SET_CAM_ACTIVE(g_cam, FALSE);
        g_camOn = false;
    }
    g_have = false;
}

static void Update() {
    float dt = std::min(N::FrameTime(), 0.1f);
    if (dt <= 0.f) return;
    if (N::PauseMenu()) return;

    Player pl = N::PlayerId();
    Ped ped   = N::PlayerPed();

    // somebody else (cutscene, mission camera, character switch) owns the screen: stay out of the way
    bool ours = g_camOn && N::RenderingCam() == g_cam;
    if (!N::GameplayCamRendering() && !ours) { g_camOn = false; g_have = false; return; }
    if (N::PlayerDead(pl) || N::Cutscene()) { ReleaseCam(); return; }

    bool inVeh   = N::InVehicle(ped) != 0;
    bool ragdoll = N::Ragdoll(ped) != 0;
    bool fp      = inVeh ? (N::VehCamView() == 4) : (N::PedCamView() == 4);
    bool aiming  = N::FreeAiming(pl) != 0;
    Vehicle veh  = inVeh ? N::VehicleOf(ped) : 0;
    float speed  = N::Speed(inVeh && veh ? (Entity)veh : (Entity)ped);
    float sf     = std::clamp(speed / (inVeh ? 28.f : 6.5f), 0.f, 1.f);   // 0 idle .. 1 fast

    const Effect& sm = g_fx[FX_SMOOTH];
    const Effect& sw = g_fx[FX_SWAY];
    const Effect& bo = g_fx[FX_BOB];
    bool smoothOn = sm.on && sm.pct > 0;
    bool swayOn   = sw.on && sw.pct > 0 && !ragdoll;
    bool bobOn    = bo.on && bo.pct > 0 && !inVeh && fp && !ragdoll && !N::Falling(ped);
    bool fpBlocked = fp && !g_fpScriptCam;

    // fade everything out while aiming so aim and crosshair always match the real camera
    g_aimBlend += ((aiming ? 1.f : 0.f) - g_aimBlend) * std::min(1.f, dt * 10.f);
    float eff = 1.f - g_aimBlend;

    if (!(smoothOn || swayOn || bobOn) || fpBlocked || (aiming && g_aimBlend > 0.99f)) {
        ReleaseCam();
        g_swayAmp = g_bobAmp = 0.f;
        return;
    }

    // ---- the real gameplay camera (this is the target we copy) ----
    Vector3 tp3 = N::CamPos();
    Vector3 tr3 = N::CamRot();
    V3    tPos  = { tp3.x, tp3.y, tp3.z };
    float tYaw = tr3.z, tPitch = tr3.x, tRoll = tr3.y;
    float fov  = N::CamFov();

    // big jumps (look behind, teleport, vehicle enter, cuts): snap instead of gliding
    if (g_have) {
        float dy = fabsf(Wrap180(tYaw - g_prevTYaw)), dp = fabsf(tPitch - g_prevTPitch);
        float ddx = tPos.x - g_prevTPos.x, ddy = tPos.y - g_prevTPos.y, ddz = tPos.z - g_prevTPos.z;
        if (dy > 50.f || dp > 40.f || ddx * ddx + ddy * ddy + ddz * ddz > 16.f) g_have = false;
    }
    g_prevTYaw = tYaw; g_prevTPitch = tPitch; g_prevTPos = tPos;
    if (!g_have) { g_a1Yaw = g_a2Yaw = tYaw; g_a1Pitch = g_a2Pitch = tPitch; g_have = true; }

    // ---- smoothing: two cascaded low-pass stages on the camera rotation ----
    float lag   = smoothOn ? powf(sm.pct / 100.f, 1.6f) * g_maxLagSec * eff : 0.f;
    float alpha = 1.f - expf(-dt / (lag + 0.0005f));
    g_a1Yaw   = Wrap180(g_a1Yaw + Wrap180(tYaw - g_a1Yaw) * alpha);
    g_a2Yaw   = Wrap180(g_a2Yaw + Wrap180(g_a1Yaw - g_a2Yaw) * alpha);
    g_a1Pitch += (tPitch - g_a1Pitch) * alpha;
    g_a2Pitch += (g_a1Pitch - g_a2Pitch) * alpha;

    // ---- sway: slow left/right + up/down drift, never any tilt ----
    g_swayAmp += ((swayOn ? (0.5f + 0.5f * sf) : 0.f) - g_swayAmp) * std::min(1.f, dt * 3.f);
    g_swayPhase1 = fmodf(g_swayPhase1 + dt * PI2 * (0.30f + 0.25f * sf), PI2 * 100.f);
    g_swayPhase2 = fmodf(g_swayPhase2 + dt * PI2 * (0.47f + 0.35f * sf), PI2 * 100.f);
    float sk    = sw.pct / 100.f * g_swayAmp * eff;
    float swayY = (sinf(g_swayPhase1) * 0.6f + sinf(g_swayPhase2 * 0.53f + 1.3f) * 0.4f) * g_swayYawDeg   * sk;
    float swayP = (sinf(g_swayPhase1 * 0.8f + 0.7f) * 0.6f + sinf(g_swayPhase2 * 0.37f) * 0.4f) * g_swayPitchDeg * sk;

    // ---- head bobbing (1st person, on foot) ----
    g_bobAmp += ((bobOn ? sf : 0.f) - g_bobAmp) * std::min(1.f, dt * 8.f);
    g_bobPhase = fmodf(g_bobPhase + dt * (1.4f + 1.4f * sf) * PI2, PI2);
    float bk   = bo.pct / 100.f * g_bobAmp * eff;
    float bobP = sinf(2.f * g_bobPhase) * g_bobPitchDeg * bk;
    float bobH = sinf(g_bobPhase)       * g_bobHeadDeg  * bk;
    float bobZ = sinf(2.f * g_bobPhase + 0.6f) * g_bobVertM * bk;
    float bobX = sinf(g_bobPhase)       * g_bobVertM * 0.5f * bk;

    // ---- final camera ----
    float yaw   = Wrap180(g_a2Yaw + swayY + bobH);
    float pitch = std::clamp(g_a2Pitch + swayP + bobP, -89.f, 89.f);

    V3 pos;
    if (fp) {
        // first person: eye position follows the real camera exactly, plus the bob
        float c = cosf(tYaw * DEG), s = sinf(tYaw * DEG);       // right vector = (cos, sin, 0)
        pos = { tPos.x + c * bobX, tPos.y + s * bobX, tPos.z + bobZ };
    } else {
        // third person: orbit around the character / vehicle so it stays centred on screen
        Vector3 pv = N::Coords(inVeh && veh ? (Entity)veh : (Entity)ped);
        V3 pivot = { pv.x, pv.y, pv.z + 0.6f };
        V3 off   = { tPos.x - pivot.x, tPos.y - pivot.y, tPos.z - pivot.z };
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
