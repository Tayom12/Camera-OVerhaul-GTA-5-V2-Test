#include "main.h"
#include "natives.h"
#include <windows.h>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <string>

namespace
{
    struct Settings
    {
        bool smoothing = true;
        bool bobbing = true;
        bool shaking = true;
        float bobWalk = 0.35f;
        float bobRun = 0.62f;
        float shakeIntensity = 0.18f;
        float smoothFactor = 0.22f;
    } cfg;

    bool g_running = true;
    bool g_wasOnFoot = false;
    bool g_shakeStarted = false;
    float g_bobPhase = 0.0f;
    float g_lastBobPitch = 0.0f;
    float g_lastBobHeading = 0.0f;

    float Clamp(float v, float lo, float hi)
    {
        return std::max(lo, std::min(v, hi));
    }

    void LoadIni()
    {
        // Simple INI reader: key=value, comments start with ; or #
        std::ifstream f("CameraOverhaul.ini");
        if (!f) return;

        std::string line;
        while (std::getline(f, line))
        {
            auto p = line.find('=');
            if (p == std::string::npos) continue;
            std::string k = line.substr(0, p);
            std::string v = line.substr(p + 1);
            if (k == "Smoothing") cfg.smoothing = (v == "1" || v == "true");
            else if (k == "HeadBobbing") cfg.bobbing = (v == "1" || v == "true");
            else if (k == "CameraShaking") cfg.shaking = (v == "1" || v == "true");
            else if (k == "WalkBob") cfg.bobWalk = Clamp((float)atof(v.c_str()), 0.0f, 1.5f);
            else if (k == "RunBob") cfg.bobRun = Clamp((float)atof(v.c_str()), 0.0f, 1.5f);
            else if (k == "ShakeIntensity") cfg.shakeIntensity = Clamp((float)atof(v.c_str()), 0.0f, 1.0f);
            else if (k == "SmoothFactor") cfg.smoothFactor = Clamp((float)atof(v.c_str()), 0.01f, 1.0f);
        }
    }

    void SaveIni()
    {
        std::ofstream f("CameraOverhaul.ini", std::ios::trunc);
        f << "[CameraOverhaul]\n"
          << "Smoothing=" << (cfg.smoothing ? 1 : 0) << "\n"
          << "HeadBobbing=" << (cfg.bobbing ? 1 : 0) << "\n"
          << "CameraShaking=" << (cfg.shaking ? 1 : 0) << "\n"
          << "WalkBob=" << cfg.bobWalk << "\n"
          << "RunBob=" << cfg.bobRun << "\n"
          << "ShakeIntensity=" << cfg.shakeIntensity << "\n"
          << "SmoothFactor=" << cfg.smoothFactor << "\n";
    }

    void ResetBob()
    {
        if (g_lastBobPitch != 0.0f || g_lastBobHeading != 0.0f)
        {
            float pitch = GET_GAMEPLAY_CAM_RELATIVE_PITCH();
            float heading = GET_GAMEPLAY_CAM_RELATIVE_HEADING();
            SET_GAMEPLAY_CAM_RELATIVE_PITCH(pitch - g_lastBobPitch, 1.0f);
            SET_GAMEPLAY_CAM_RELATIVE_HEADING(heading - g_lastBobHeading);
        }
        g_lastBobPitch = 0.0f;
        g_lastBobHeading = 0.0f;
        g_bobPhase = 0.0f;
    }

    void Tick()
    {
        Ped ped = PLAYER_PED_ID();
        if (!DOES_ENTITY_EXIST(ped) || IS_ENTITY_DEAD(ped, false))
        {
            ResetBob();
            return;
        }

        const bool firstPerson = (GET_FOLLOW_PED_CAM_VIEW_MODE() == 4);
        const bool onFoot = !IS_PED_IN_ANY_VEHICLE(ped, false);
        const bool moving = IS_PED_MOVING(ped);
        const bool sprinting = IS_PED_SPRINTING(ped);

        // Smoothing is deliberately non-invasive in this baseline:
        // it does not rewrite camera rotation, avoiding mouse drift and preserving
        // GTA V's own motion-blur pipeline. The setting is retained for the next
        // camera-input implementation stage.
        if (cfg.smoothing)
        {
            // Intentionally leave GTA's native look input and motion blur untouched.
        }

        if (cfg.bobbing && firstPerson && onFoot && moving)
        {
            const float speed = GET_ENTITY_SPEED(ped);
            const float strength = sprinting ? cfg.bobRun : cfg.bobWalk;
            const float phaseRate = sprinting ? 11.0f : 8.0f;
            g_bobPhase += GET_FRAME_TIME() * phaseRate * Clamp(speed / 2.5f, 0.35f, 1.6f);

            const float pitchOffset = std::sin(g_bobPhase * 2.0f) * strength * 0.22f;
            const float headingOffset = std::sin(g_bobPhase) * strength * 0.10f;

            // Apply only the difference from the previous frame so offsets do not accumulate.
            const float dp = pitchOffset - g_lastBobPitch;
            const float dh = headingOffset - g_lastBobHeading;
            SET_GAMEPLAY_CAM_RELATIVE_PITCH(GET_GAMEPLAY_CAM_RELATIVE_PITCH() + dp, 1.0f);
            SET_GAMEPLAY_CAM_RELATIVE_HEADING(GET_GAMEPLAY_CAM_RELATIVE_HEADING() + dh);
            g_lastBobPitch = pitchOffset;
            g_lastBobHeading = headingOffset;
            g_wasOnFoot = true;
        }
        else
        {
            ResetBob();
        }

        // Use GTA's native camera shake system so built-in motion blur remains active.
        if (cfg.shaking && moving && !g_shakeStarted && cfg.shakeIntensity > 0.001f)
        {
            SHAKE_GAMEPLAY_CAM("HAND_SHAKE", cfg.shakeIntensity);
            g_shakeStarted = true;
        }
        else if ((!cfg.shaking || !moving) && g_shakeStarted)
        {
            STOP_GAMEPLAY_CAM_SHAKING(true);
            g_shakeStarted = false;
        }
    }

    void ScriptMain()
    {
        LoadIni();
        while (g_running)
        {
            Tick();
            WAIT(0);
        }
        ResetBob();
        if (g_shakeStarted) STOP_GAMEPLAY_CAM_SHAKING(true);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hModule);
        scriptRegister(hModule, ScriptMain);
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        g_running = false;
        scriptUnregister(hModule);
    }
    return TRUE;
}
