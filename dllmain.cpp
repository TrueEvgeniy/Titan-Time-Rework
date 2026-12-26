#include <windows.h>
#include <cstdint>
#include <cstring>
#include "MinHook.h"

// Адреса из willrock.exe (база 0x00400000)
constexpr uintptr_t ADDR_BASE              = 0x00400000;
constexpr uintptr_t ADDR_WEAPON_UPDATE     = 0x00417F50;
constexpr uintptr_t ADDR_PLAYER_UPDATE     = 0x0041E0C0;
constexpr uintptr_t ADDR_PROJECTILE_UPDATE = 0x00508F50;
constexpr uintptr_t ADDR_SET_TIMESCALE     = 0x00510CF0;
constexpr uintptr_t ADDR_SET_TS_MOV        = 0x00510D12;
constexpr uintptr_t ADDR_TIMESCALE         = 0x006354E8;
constexpr uintptr_t ADDR_PLAYER_PTR        = 0x00641BF8;
constexpr uintptr_t ADDR_DT                = 0x0098E9F4;

constexpr uintptr_t OFFSET_WEAPON_OWNER       = 0x1A3;
constexpr uintptr_t OFFSET_PROJ_MOVER         = 0x16B;
constexpr uintptr_t OFFSET_MOVER_IGNORE_LIST  = 0x94;
constexpr uintptr_t OFFSET_MOVER_IGNORE_COUNT = 0xA8;

using PlayerUpdate_t     = void(__thiscall*)(void* thisPtr);
using WeaponUpdate_t     = void(__thiscall*)(void* thisPtr);
using ProjectileUpdate_t = void(__thiscall*)(void* thisPtr);
using SetTimeScale_t     = void(__stdcall*)(float scale);

static PlayerUpdate_t     oPlayerUpdate     = nullptr;
static WeaponUpdate_t     oWeaponUpdate     = nullptr;
static ProjectileUpdate_t oProjectileUpdate = nullptr;
static SetTimeScale_t     oSetTimeScale     = nullptr;

static bool g_initialized          = false;
static bool g_inUnscaledScope      = false;
static bool g_scaleChangedInUpdate = false;

static bool CheckBytes(uintptr_t addr, const uint8_t* expected, size_t len) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == 0) {
        return false;
    }
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
        return false;
    }
    uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    if (addr + len > regionEnd) {
        return false;
    }
    return std::memcmp(reinterpret_cast<const void*>(addr), expected, len) == 0;
}

static bool IsCompatibleExecutable() {
    if (reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)) != ADDR_BASE) {
        return false;
    }

    // 0041E0C0: sub esp, 74h; push ebx
    static constexpr uint8_t sigPlayerUpdate[] = { 0x83, 0xEC, 0x74, 0x53 };
    // 00510D12: mov [006354E8h], eax (внутри SetTimeScale)
    static constexpr uint8_t sigSetTimeScale[] = { 0xA3, 0xE8, 0x54, 0x63, 0x00 };

    return CheckBytes(ADDR_PLAYER_UPDATE, sigPlayerUpdate, sizeof(sigPlayerUpdate)) &&
           CheckBytes(ADDR_SET_TS_MOV, sigSetTimeScale, sizeof(sigSetTimeScale));
}

template <typename Fn>
static void RunUnscaled(Fn&& fn) {
    volatile float* pTimeScale = reinterpret_cast<volatile float*>(ADDR_TIMESCALE);
    volatile float* pDt        = reinterpret_cast<volatile float*>(ADDR_DT);

    float savedScale = *pTimeScale;
    float savedDt    = *pDt;

    if (!g_inUnscaledScope && savedScale > 0.001f && savedScale < 0.999f) {
        float realDt = savedDt / savedScale;
        if (realDt > 0.1f) {
            realDt = 0.1f;
        }

        *pDt        = realDt;
        *pTimeScale = 1.0f;

        g_inUnscaledScope      = true;
        g_scaleChangedInUpdate = false;

        fn();

        g_inUnscaledScope = false;
        *pDt              = savedDt;

        if (!g_scaleChangedInUpdate) {
            *pTimeScale = savedScale;
        }
        return;
    }

    fn();
}

static bool IsPlayerProjectile(void* proj) {
    void* player = *reinterpret_cast<void* const*>(ADDR_PLAYER_PTR);
    if (proj == nullptr || player == nullptr) {
        return false;
    }

    void* mover = *reinterpret_cast<void* const*>(
        reinterpret_cast<uintptr_t>(proj) + OFFSET_PROJ_MOVER
    );
    if (mover == nullptr) {
        return false;
    }

    int32_t ignoreCount = *reinterpret_cast<const int32_t*>(
        reinterpret_cast<uintptr_t>(mover) + OFFSET_MOVER_IGNORE_COUNT
    );
    if (ignoreCount <= 0 || ignoreCount > 5) {
        return false;
    }

    auto* ignoreList = reinterpret_cast<void* const*>(
        reinterpret_cast<uintptr_t>(mover) + OFFSET_MOVER_IGNORE_LIST
    );
    for (int32_t i = 0; i < ignoreCount; ++i) {
        if (ignoreList[i] == player) {
            return true;
        }
    }
    return false;
}

static void __stdcall hkSetTimeScale(float scale) {
    if (g_inUnscaledScope) {
        g_scaleChangedInUpdate = true;
    }
    oSetTimeScale(scale);
}

static void __fastcall hkPlayerUpdate(void* thisPtr, void* /*edx*/) {
    RunUnscaled([thisPtr]() {
        oPlayerUpdate(thisPtr);
    });
}

static void __fastcall hkWeaponUpdate(void* thisPtr, void* /*edx*/) {
    void* player = *reinterpret_cast<void* const*>(ADDR_PLAYER_PTR);
    if (thisPtr != nullptr && player != nullptr) {
        void* owner = *reinterpret_cast<void* const*>(
            reinterpret_cast<uintptr_t>(thisPtr) + OFFSET_WEAPON_OWNER
        );
        if (owner == player) {
            RunUnscaled([thisPtr]() {
                oWeaponUpdate(thisPtr);
            });
            return;
        }
    }

    oWeaponUpdate(thisPtr);
}

static void __fastcall hkProjectileUpdate(void* thisPtr, void* /*edx*/) {
    if (IsPlayerProjectile(thisPtr)) {
        RunUnscaled([thisPtr]() {
            oProjectileUpdate(thisPtr);
        });
        return;
    }

    oProjectileUpdate(thisPtr);
}

static DWORD WINAPI InitThread(LPVOID) {
    if (!IsCompatibleExecutable()) {
        return 0;
    }

    if (MH_Initialize() != MH_OK) {
        return 1;
    }

    MH_STATUS s1 = MH_CreateHook(
        reinterpret_cast<LPVOID>(ADDR_PLAYER_UPDATE),
        reinterpret_cast<LPVOID>(&hkPlayerUpdate),
        reinterpret_cast<LPVOID*>(&oPlayerUpdate)
    );

    MH_STATUS s2 = MH_CreateHook(
        reinterpret_cast<LPVOID>(ADDR_WEAPON_UPDATE),
        reinterpret_cast<LPVOID>(&hkWeaponUpdate),
        reinterpret_cast<LPVOID*>(&oWeaponUpdate)
    );

    MH_STATUS s3 = MH_CreateHook(
        reinterpret_cast<LPVOID>(ADDR_PROJECTILE_UPDATE),
        reinterpret_cast<LPVOID>(&hkProjectileUpdate),
        reinterpret_cast<LPVOID*>(&oProjectileUpdate)
    );

    MH_STATUS s4 = MH_CreateHook(
        reinterpret_cast<LPVOID>(ADDR_SET_TIMESCALE),
        reinterpret_cast<LPVOID>(&hkSetTimeScale),
        reinterpret_cast<LPVOID*>(&oSetTimeScale)
    );

    if (s1 != MH_OK || s2 != MH_OK || s3 != MH_OK || s4 != MH_OK ||
        MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        MH_Uninitialize();
        return 1;
    }

    g_initialized = true;
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpvReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        HANDLE hThread = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (hThread) {
            CloseHandle(hThread);
        }
    } else if (reason == DLL_PROCESS_DETACH && lpvReserved == nullptr && g_initialized) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
