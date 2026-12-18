# Camera Overhaul — ASI source project

Target: GTA V Legacy + ScriptHookV (C++ ASI)

## Current project status
This is a **source starter**, not a compiled `.asi`. It needs the official ScriptHookV SDK
headers and import library (`inc/main.h`, `inc/natives.h`, `lib/ScriptHookV.lib`) to build.

The current source implements a subtle first-person on-foot bob and uses GTA's native
camera-shake functions. It intentionally leaves the camera's mouse-look path untouched:
that preserves the game's motion-blur pipeline and avoids camera drift.

**Important:** the `Smoothing` setting is currently a placeholder. True mouse-input
smoothing needs a carefully tested input-hook/camera-control implementation; this source
does not pretend that feature is already active.

## Build
Create a Visual Studio x64 DLL project, add `src/CameraOverhaul.cpp`, set C++17, and:
- Include directory: `<ScriptHookV SDK>/inc`
- Library directory: `<ScriptHookV SDK>/lib`
- Link: `ScriptHookV.lib`
- Output name: `CameraOverhaul.asi`
- Configuration: Release / x64

Copy `CameraOverhaul.asi` and `CameraOverhaul.ini` beside `GTA5.exe`.
Requires ScriptHookV and an ASI loader.

## Notes
This is an initial implementation scaffold and must be compiled and tested in-game.
