// Camera Overhaul - GTA V (Script Hook V)
//
//  - Smoothing   : very smooth camera, on foot + in vehicles, 1st + 3rd person
//  - Sway        : slow sway using the game's own camera shake (type is its own menu option)
//  - Head bobbing: 1st person on foot, locked to your footsteps
//  - Motion blur : blur for the smoothed camera
// Smoothing, bobbing and blur render a smoothed copy of the game camera, so the game's own
// camera is never touched (no drifting, motion blur and view transitions keep working).
// Menu: F10. Numpad: 8/2 select row, 4/6 change (intensity, or sway type), -/+ (num) +/-1,
//                    5 on/off, 0 save.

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
enum { FX_SMOOTH = 0, FX_SWAY = 1, FX_BOB = 2, FX_BLUR = 3, FX_COUNT = 4 };
enum { ROW_SMOOTH = 0, ROW_SWAY = 1, ROW_TYPE = 2, ROW_BOB = 3, ROW_BLUR = 4, ROW_COUNT = 5 };
static const int kRowFx[ROW_COUNT] = { FX_SMOOTH, FX_SWAY, -1, FX_BOB, FX_BLUR };   // -1 = not an effect row
struct Effect { bool on; int pct; };

static HMODULE g_module;
static char    g_iniPath[MAX_PATH];
static Effect  g_fx[FX_COUNT] = { {true, 40}, {true, 50}, {true, 50}, {true, 50} };
static const char* kSection[FX_COUNT] = { "Smoothing", "Sway", "HeadBobbing", "MotionBlur" };
static const char* kName[FX_COUNT]    = { "Camera Smoothing", "Camera Sway", "Head Bobbing", "Motion Blur" };
static const char* kScope[FX_COUNT]   = { "1st+3rd, foot+vehicle", "1st+3rd, foot+vehicle",
                                          "1st person, every footstep", "smoothed camera, all views" };

static const char* kShakeTypes[] = { "DRUNK_SHAKE", "FAMILY5_DRUG_TRIP_SHAKE",
                                     "ROAD_VIBRATION_SHAKE", "HAND_SHAKE" };
static const int kShakeCount = (int)(sizeof(kShakeTypes) / sizeof(kShakeTypes[0]));

static int   g_menuKey      = VK_F10;
static float g_maxLagSec    = 0.30f;   // smoothing time constant per stage at 100% (2 stages)
static int   g_fpEffects    = 1;       // smoothing + bobbing in first person (0 = leave first person untouched)
static float g_nearClipFP   = 0.15f;   // first person near clip (hides the head)
static float g_fpForward    = 0.08f;   // first person on foot: camera moves this far forward (hides the eyes)
static float g_farClip      = 3000.f;
static float g_latency      = 1.0f;    // frames of camera lag compensated for moving vehicles / characters
static float g_blurMax      = 1.0f;    // motion blur strength at 100%
static int   g_cineOwnSway  = 0;       // 1 = add our own sway to the smoothed camera
static float g_ownSwayYaw   = 2.20f, g_ownSwayPitch = 1.40f;
static char  g_swayType[48] = "DRUNK_SHAKE";
static bool  g_swayTypeChanged = false;
static float g_swayMaxAmp   = 2.00f;
static float g_bobPitchDeg  = 0.80f;   // dip at every footstep at 100%
static float g_bobHeadDeg   = 0.90f;   // lean toward the planted foot at 100%
static float g_bobVertM     = 0.030f;  // head moves down at every footstep (metres at 100%)
static float g_bobLatM      = 0.020f;  // head moves toward the planted foot (metres at 100%)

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
    g_maxLagSec    = f("SmoothingMaxLagSeconds", g_maxLagSec);
    g_fpEffects    = GetPrivateProfileIntA("Tuning", "FirstPersonEffects", 1, g_iniPath);
    g_nearClipFP   = f("FirstPersonNearClip", g_nearClipFP);
    g_fpForward    = f("FirstPersonForwardMeters", g_fpForward);
    g_farClip      = f("FarClip", g_farClip);
    g_latency      = f("LatencyFrames", g_latency);
    g_blurMax      = f("MotionBlurMax", g_blurMax);
    g_cineOwnSway  = GetPrivateProfileIntA("Tuning", "OwnSway", 0, g_iniPath);
    g_ownSwayYaw   = f("OwnSwayYawDegrees", g_ownSwayYaw);
    g_ownSwayPitch = f("OwnSwayPitchDegrees", g_ownSwayPitch);
    g_swayMaxAmp   = f("SwayMaxAmplitude", g_swayMaxAmp);
    g_bobPitchDeg  = f("BobPitchDegrees", g_bobPitchDeg);
    g_bobHeadDeg   = f("BobHeadingDegrees", g_bobHeadDeg);
    g_bobVertM     = f("BobVerticalMeters", g_bobVertM);
    g_bobLatM      = f("BobSidewaysMeters", g_bobLatM);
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
    bool typeRow = (g_sel == ROW_TYPE);
    Effect* e = typeRow ? nullptr : &g_fx[kRowFx[g_sel]];
    switch (key) {
    case VK_NUMPAD8: if (!wasDown) g_sel = (g_sel + ROW_COUNT - 1) % ROW_COUNT; break;
    case VK_NUMPAD2: if (!wasDown) g_sel = (g_sel + 1) % ROW_COUNT; break;
    case VK_NUMPAD6: if (typeRow) { if (!wasDown) CycleShakeType(+1); } else e->pct = std::min(100, e->pct + 5); break;
    case VK_NUMPAD4: if (typeRow) { if (!wasDown) CycleShakeType(-1); } else e->pct = std::max(0, e->pct - 5); break;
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

struct V3 { float x, y, z; };
static V3 RotZ(V3 v, float deg) { float c = cosf(deg * DEG), s = sinf(deg * DEG); return { v.x * c - v.y * s, v.x * s + v.y * c, v.z }; }
static V3 RotX(V3 v, float deg) { float c = cosf(deg * DEG), s = sinf(deg * DEG); return { v.x, v.y * c - v.z * s, v.y * s + v.z * c }; }

// ---------------------------------------------------------------- state
static Cam   g_cam = 0;
static bool  g_camOn = false;
static bool  g_have = false;
static float g_a1Yaw, g_a1Pitch, g_a2Yaw, g_a2Pitch;
static float g_prevTYaw, g_prevTPitch; static V3 g_prevTPos;
static float g_aimBlend = 0.f;
static float g_ownPhase1, g_ownPhase2, g_ownAmp;

static float g_cooldown = 0.f;
static bool  g_stateInit = false, g_prevFp = false, g_prevVeh = false, g_prevSprint = false;
static bool  g_fpLike = false;
static Ped   g_lastPed = 0;
static float g_shakeCheck = 0.f, g_swayAmp = 0.f;
static bool  g_shaking = false;
static float g_time = 0.f;

// bobbing, locked to the footsteps
struct Foot { int bone; float z1, z2, peak, lastStep; bool init; };
static Foot  g_feet[2] = { { 14201, 0, 0, 0, -9, false },    // SKEL_L_Foot
                           { 52301, 0, 0, 0, -9, false } };  // SKEL_R_Foot
static float g_bobPhase = 0.f, g_bobAmp = 0.f;

static void StopSway() { if (g_shaking) { N::ShakeStop(); g_shaking = false; } g_swayAmp = 0.f; }

static void ReleaseCam() {
    if (g_camOn) {
        if (N::RenderingCam() == g_cam) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE);
        CAM::SET_CAM_ACTIVE(g_cam, FALSE);
        g_camOn = false;
    }
    g_have = false;
}

static void ResetAll() {
    g_have = false;
    for (auto& f : g_feet) f.init = false;
    g_bobAmp = 0.f;
    StopSway();
    g_cooldown = 0.f;
    g_stateInit = false;
}

// ---------------------------------------------------------------- smoothed camera
struct Fx { float bobH, bobP, bobZ, bobX; int smPct; int swayPct; int blurPct; };

static void Cine(float dt, Entity ent, Ped ped, bool inVeh, bool fp, float sf, const Fx& fx) {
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
    float lag   = fx.smPct > 0 ? powf(fx.smPct / 100.f, 1.6f) * g_maxLagSec * eff : 0.f;
    float alpha = 1.f - expf(-dt / (lag + 0.0005f));
    g_a1Yaw   = Wrap180(g_a1Yaw + Wrap180(tYaw - g_a1Yaw) * alpha);
    g_a2Yaw   = Wrap180(g_a2Yaw + Wrap180(g_a1Yaw - g_a2Yaw) * alpha);
    g_a1Pitch += (tPitch - g_a1Pitch) * alpha;
    g_a2Pitch += (g_a1Pitch - g_a2Pitch) * alpha;

    float yaw = g_a2Yaw + fx.bobH * eff, pitch = g_a2Pitch + fx.bobP * eff;

    if (g_cineOwnSway && fx.swayPct > 0) {          // optional: own sway if the game shake doesn't show on this camera
        g_ownAmp += ((0.7f + 0.3f * sf) - g_ownAmp) * std::min(1.f, dt * 3.f);
        g_ownPhase1 = fmodf(g_ownPhase1 + dt * PI2 * (0.30f + 0.25f * sf), PI2 * 100.f);
        g_ownPhase2 = fmodf(g_ownPhase2 + dt * PI2 * (0.47f + 0.35f * sf), PI2 * 100.f);
        float sk = fx.swayPct / 100.f * g_ownAmp * eff;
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
        float c = cosf(tYaw * DEG), s = sinf(tYaw * DEG);       // right vector = (cos, sin, 0)
        pos = { pred.x + c * fx.bobX * eff, pred.y + s * fx.bobX * eff, pred.z + fx.bobZ * eff };
        if (!inVeh) {                                           // slide forward so the eyes stay behind the camera
            float cp = cosf(pitch * DEG);
            pos.x += -sinf(yaw * DEG) * cp * g_fpForward;
            pos.y +=  cosf(yaw * DEG) * cp * g_fpForward;
            pos.z +=  sinf(pitch * DEG)    * g_fpForward;
        }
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
    CAM::SET_CAM_MOTION_BLUR_STRENGTH(g_cam, fx.blurPct > 0 ? fx.blurPct / 100.f * g_blurMax : 0.f);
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
    bool aiming  = N::FreeAiming(pl) != 0;
    Entity ent   = inVeh ? (Entity)N::VehicleOf(ped) : (Entity)ped;
    if (!ent) ent = (Entity)ped;
    float speed  = N::Speed(ent);
    float sf     = std::clamp(speed / (inVeh ? 28.f : 6.5f), 0.f, 1.f);

    // first person? (view mode, or the camera sits right at the character's head)
    bool viewFp = inVeh ? (N::VehCamView() == 4) : (N::PedCamView() == 4);
    {
        Vector3 c = N::CamPos(), h = N::Bone(ped, 31086);      // SKEL_Head
        float dx = c.x - h.x, dy = c.y - h.y, dz = c.z - h.z;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < 0.8f * 0.8f) g_fpLike = true; else if (d2 > 1.4f * 1.4f) g_fpLike = false;
    }
    bool fp = viewFp || g_fpLike;
    bool sprintTP = N::CtrlNorm(21) > 0.5f && !inVeh && !fp;

    // leave the camera alone while the game transitions (view change, vehicle in/out, sprint start/stop)
    if (g_stateInit) {
        float cd = 0.f;
        if (fp != g_prevFp || inVeh != g_prevVeh) cd = 1.2f;
        else if (sprintTP != g_prevSprint)        cd = 1.5f;
        if (cd > 0.f) { ReleaseCam(); g_cooldown = std::max(g_cooldown, cd); }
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

    // ---- head bobbing: smooth bob whose phase is locked to the footsteps ----
    const Effect& bo = g_fx[FX_BOB];
    bool onFoot  = !inVeh && !ragdoll;
    bool bobWant = bo.on && bo.pct > 0 && onFoot && fp && !N::Falling(ped) && !aiming && speed > 0.6f;
    float f_cycle = 0.9f + 0.8f * sf;                                   // one cycle = left step + right step
    g_bobPhase = fmodf(g_bobPhase + dt * f_cycle * PI2, PI2);
    if (onFoot) {
        float rootZ = N::Coords(ped).z;
        for (int i = 0; i < 2; ++i) {
            Foot& f = g_feet[i];
            float zr = N::Bone(ped, f.bone).z - rootZ;
            if (f.init) {
                if (zr > f.peak) f.peak = zr; else f.peak = std::max(zr, f.peak - 0.25f * dt);
                bool lowest = (f.z2 > f.z1 + 0.0005f) && (zr >= f.z1 - 0.0005f);   // the foot just landed
                if (lowest && (f.peak - f.z1) > 0.04f && (g_time - f.lastStep) > 0.14f) {
                    f.lastStep = g_time; f.peak = f.z1;
                    float target = (i == 0) ? 0.f : PI;                 // left foot lands at 0, right foot at PI
                    g_bobPhase = fmodf(g_bobPhase + WrapPi(target - g_bobPhase) * 0.4f + PI2, PI2);
                }
            }
            f.z2 = f.z1; f.z1 = zr; f.init = true;
        }
    } else for (auto& f : g_feet) f.init = false;

    g_bobAmp += ((bobWant ? (0.45f + 0.55f * sf) : 0.f) - g_bobAmp) * std::min(1.f, dt * 8.f);
    if (g_bobAmp < 0.002f) g_bobAmp = 0.f;
    float bk = bo.pct / 100.f * g_bobAmp;
    float c1 = cosf(g_bobPhase), c2 = cosf(2.f * g_bobPhase);
    Fx fx;
    fx.bobP = -c2 * g_bobPitchDeg * bk;          // dip at every footstep, rise in between
    fx.bobH =  c1 * g_bobHeadDeg  * bk;          // lean toward the planted foot
    fx.bobZ = -c2 * g_bobVertM    * bk;
    fx.bobX = -c1 * g_bobLatM     * bk;

    // ---- smoothed camera (smoothing + bobbing + blur) ----
    const Effect& sm = g_fx[FX_SMOOTH];
    const Effect& bl = g_fx[FX_BLUR];
    fx.smPct   = (sm.on && sm.pct > 0) ? sm.pct : 0;
    fx.swayPct = sw.on ? sw.pct : 0;
    fx.blurPct = bl.on ? bl.pct : 0;

    g_aimBlend += ((aiming ? 1.f : 0.f) - g_aimBlend) * std::min(1.f, dt * 10.f);
    bool wantCam = (fx.smPct > 0 || g_bobAmp > 0.f) && g_cooldown <= 0.f && !sprintTP && !ragdoll &&
                   !(fp && !g_fpEffects) && !(aiming && g_aimBlend > 0.99f);
    if (wantCam) Cine(dt, ent, ped, inVeh, fp, sf, fx);
    else ReleaseCam();
}

// ---------------------------------------------------------------- menu
static void DrawMenu() {
    if (!g_menu) return;
    const float x = 0.02f, y = 0.05f, w = 0.27f, rowH = 0.052f;
    float total = 0.045f + rowH * ROW_COUNT + 0.06f;
    N::DrawRect(x + w / 2, y + total / 2, w, total, 0, 0, 0, 170);
    N::Text("CAMERA OVERHAUL", x + 0.01f, y + 0.005f, 0.45f, 255, 255, 255);

    for (int row = 0; row < ROW_COUNT; ++row) {
        float ry = y + 0.045f + row * rowH;
        if (row == g_sel) N::DrawRect(x + w / 2, ry + 0.022f, w - 0.01f, rowH - 0.004f, 255, 255, 255, 40);
        char line[96];

        if (row == ROW_TYPE) {                                   // sway type: its own option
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
