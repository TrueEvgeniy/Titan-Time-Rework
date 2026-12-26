# Will Rock — Titan Time Rework

A lightweight ASI mod for **Will Rock (2003)** that decouples player time from world time during the **Titan Time** (slow-motion) ability.

While enemies, physics, and the environment slow down as usual, Will Rock keeps full normal speed for movement, jumping, aiming, firing, reloading, and viewmodel animations. The ability duration remains unchanged.

> **Note:** Intended for single-player campaign only (the Titan Time ability is disabled by the game in multiplayer).

## Installation

1. Download the latest release archive (`WillRock_TitanTimeRework.zip`).
2. Extract `WillRockTimeMod.asi` and `winmm.dll` into the folder containing `willrock.exe` (usually `Will Rock\bin`).
   - *If you download [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) (32-bit) separately:* you **must rename `dinput8.dll` to `winmm.dll`** — `willrock.exe` does not load `dinput8.dll` automatically.
3. Launch the game as usual.

## Uninstallation

Delete `WillRockTimeMod.asi` and `winmm.dll` from the game folder.

## Compatibility

The mod verifies executable byte signatures before hooking and safely disables itself on unsupported builds instead of crashing.
- **Tested `willrock.exe` SHA-256:** `88419e5f57a2d14e4532c17ab298996f638a7fd2b2e1809bf5b8095ac28addd5`

## Building from Source

Requires **MSVC Build Tools (x86)** and [MinHook](https://github.com/TsudaKageyu/minhook) placed in `minhook/`.

Open **x86 Native Tools Command Prompt** and run:
```bat
cl /LD /MT /O2 /EHsc /DNDEBUG /I minhook\include dllmain.cpp minhook\src\buffer.c minhook\src\hook.c minhook\src\trampoline.c minhook\src\hde\hde32.c /Fe:WillRockTimeMod.asi
