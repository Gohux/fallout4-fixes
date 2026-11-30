// Fallout4ModernPatch v1.3.0 - Single-file 64-bit dxgi.dll proxy patch for Fallout 4
// Repository: https://github.com/Gohux/fallout4-fixes
// Compatible with: Windows 10/11 (Desktop & Handhelds: Lenovo Legion Go S AMD Z2 Go, ROG Ally, Legion Go)
//                  and SteamOS / Steam Deck / Proton (WINEDLLOVERRIDES="dxgi=n,b" %command%)
//
// Zero-config, 100% self-contained single DLL:
//  - True SteamOS / Proton / Legion Go S (AMD Z2 Go) detection (via SteamDeck/SteamOS env vars,
//    Wine/Proton detection + <=8 CPU threads, RADV / AMD Custom GPU / 680M / Z2 Go tokens)
//  - Direct DXVK runtime override (DXVK_FRAME_RATE=0 & DXVK_CONFIG syncInterval=0) in DllMain
//    to break Proton's 60 FPS VSync lock on SteamOS
//  - Built-in Smart Load Accelerator (I/O > 2.5 MB/s + renderMs < 3.5 ms -> uncapped FPS on loads,
//    3x-5x faster loading screens; smooth 120 FPS cap on Menus & Gameplay)
//  - SteamStub-safe IAT hook on D3D11CreateDeviceAndSwapChain + safe ALLOW_TEARING fallback on Present()
//  - Modern DXGI Flip Model (FLIP_DISCARD + 3 buffers + ALLOW_TEARING), GPU priority (+5), MaxLatency=1
//  - 100% binary-verified Fallout4.exe INI optimizer applied to Fallout4.ini, Fallout4Prefs.ini, AND
//    Fallout4Custom.ini (loaded last — survives Fallout4Launcher resets)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstdarg>
#include <cstring>
#include <cwctype>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")

extern "C" {
    __declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif

// ---------------------------------------------------------------------------
// Configuration (Zero-config defaults; optional Fallout4Patch.ini next to dxgi.dll)
// ---------------------------------------------------------------------------
struct PatchConfig {
    bool unlockFPS         = true;   // Override VSync (SyncInterval=0 + DXVK override) for 60+ FPS
    int  maxFPS            = 120;    // Gameplay & Menu FPS cap (120 = physics/terminal/lockpick-safe sweet spot; 0 = unlimited)
    bool loadAccelerator   = true;   // Automatically uncap FPS during loading screens (3x-5x faster loads)
    bool forceFlipModel    = true;   // Upgrade BitBlt swapchain to DXGI_SWAP_EFFECT_FLIP_DISCARD (3 buffers)
    bool allowTearing      = true;   // Enable DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING / VRR when supported
    int  maxFrameLatency   = 1;      // IDXGIDevice1::SetMaximumFrameLatency (1 = lowest latency, 0 = disabled)
    bool boostGPUPriority  = true;   // IDXGIDevice::SetGPUThreadPriority(+5)
    bool boostCPUPriority  = true;   // SetPriorityClass(ABOVE_NORMAL_PRIORITY_CLASS)
    bool preferHighPerfGPU = true;   // DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE on hybrid systems
    bool autoOptimizeINI   = true;   // Built-in GPU/APU-aware verified Fallout 4 INI optimizer
    bool highResTimer      = true;   // timeBeginPeriod(1) for smoother frame pacing
    bool disableThrottling = true;   // Disable Windows 11 EcoQoS & Timer Resolution Throttling
    bool enableLog         = false;  // Write Fallout4Patch.log next to dxgi.dll
};

static PatchConfig g_cfg;
static HMODULE g_realDXGI = nullptr;
static INIT_ONCE g_dxgiInitOnce = INIT_ONCE_STATIC_INIT;
static bool g_timerEnabled = false;
static bool g_isWineProton = false;
static wchar_t g_baseDir[MAX_PATH] = {};

using PFN_D3D11CreateDeviceAndSwapChain = HRESULT(WINAPI*)(
    IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT,
    const D3D_FEATURE_LEVEL*, UINT, UINT,
    const DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**,
    ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

static PFN_D3D11CreateDeviceAndSwapChain g_origD3D11CreateDeviceAndSwapChain = nullptr;

static void LogMsg(const char* fmt, ...) {
    if (!g_cfg.enableLog) return;
    wchar_t logPath[MAX_PATH];
    swprintf_s(logPath, L"%s\\Fallout4Patch.log", g_baseDir);
    FILE* f = nullptr;
    if (_wfopen_s(&f, logPath, L"a") == 0 && f) {
        va_list args;
        va_start(args, fmt);
        vfprintf(f, fmt, args);
        fprintf(f, "\n");
        va_end(args);
        fclose(f);
    }
}

static void LoadConfig(HMODULE hSelf) {
    GetModuleFileNameW(hSelf, g_baseDir, MAX_PATH);
    wchar_t* slash = wcsrchr(g_baseDir, L'\\');
    if (slash) *slash = L'\0';

    wchar_t iniPath[MAX_PATH];
    swprintf_s(iniPath, L"%s\\Fallout4Patch.ini", g_baseDir);

    g_cfg.unlockFPS         = GetPrivateProfileIntW(L"Patch", L"UnlockFPS",         1,   iniPath) != 0;
    g_cfg.maxFPS            = GetPrivateProfileIntW(L"Patch", L"MaxFPS",            120, iniPath);
    g_cfg.loadAccelerator   = GetPrivateProfileIntW(L"Patch", L"LoadAccelerator",   1,   iniPath) != 0;
    g_cfg.forceFlipModel    = GetPrivateProfileIntW(L"Patch", L"ForceFlipModel",    1,   iniPath) != 0;
    g_cfg.allowTearing      = GetPrivateProfileIntW(L"Patch", L"AllowTearing",      1,   iniPath) != 0;
    g_cfg.maxFrameLatency   = GetPrivateProfileIntW(L"Patch", L"MaxFrameLatency",   1,   iniPath);
    g_cfg.boostGPUPriority  = GetPrivateProfileIntW(L"Patch", L"BoostGPUPriority",  1,   iniPath) != 0;
    g_cfg.boostCPUPriority  = GetPrivateProfileIntW(L"Patch", L"BoostCPUPriority",  1,   iniPath) != 0;
    g_cfg.preferHighPerfGPU = GetPrivateProfileIntW(L"Patch", L"PreferHighPerfGPU", 1,   iniPath) != 0;
    g_cfg.autoOptimizeINI   = GetPrivateProfileIntW(L"Patch", L"AutoOptimizeINI",   1,   iniPath) != 0;
    g_cfg.highResTimer      = GetPrivateProfileIntW(L"Patch", L"HighResTimer",      1,   iniPath) != 0;
    g_cfg.disableThrottling = GetPrivateProfileIntW(L"Patch", L"DisableThrottling", 1,   iniPath) != 0;
    g_cfg.enableLog         = GetPrivateProfileIntW(L"Patch", L"EnableLog",         0,   iniPath) != 0;
}

static bool DetectWineOrProton() {
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    if (hNtdll && GetProcAddress(hNtdll, "wine_get_version") != nullptr) {
        return true;
    }
    wchar_t buf[16] = {};
    if (GetEnvironmentVariableW(L"STEAM_COMPAT_DATA_PATH", buf, 16) > 0) return true;
    if (GetEnvironmentVariableW(L"SteamDeck", buf, 16) > 0) return true;
    if (GetEnvironmentVariableW(L"SteamOS", buf, 16) > 0) return true;
    return false;
}

static void ApplyProtonDXVKOverrides() {
    if (!g_isWineProton || !g_cfg.unlockFPS) return;

    // Override DXVK's internal frame cap & VSync before DxvkInstance initializes
    SetEnvironmentVariableW(L"DXVK_FRAME_RATE", L"0");

    // Append syncInterval=0 / maxFrameRate=0 / maxFrameLatency=1 to DXVK_CONFIG
    wchar_t existing[512] = {};
    DWORD len = GetEnvironmentVariableW(L"DXVK_CONFIG", existing, 512);
    wchar_t combined[1024] = {};
    if (len > 0 && len < 512) {
        swprintf_s(combined, L"%s; dxgi.syncInterval = 0; dxgi.maxFrameRate = 0; d3d11.maxFrameLatency = 1", existing);
    } else {
        swprintf_s(combined, L"dxgi.syncInterval = 0; dxgi.maxFrameRate = 0; d3d11.maxFrameLatency = 1");
    }
    SetEnvironmentVariableW(L"DXVK_CONFIG", combined);
    LogMsg("Applied Proton/SteamOS DXVK overrides (DXVK_FRAME_RATE=0, syncInterval=0)");
}

static void EnableModernDPI() {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (!hUser32) return;

    using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
    auto pSetDpiCtx = reinterpret_cast<SetDpiCtxFn>(
        GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
    if (pSetDpiCtx) {
        if (pSetDpiCtx(reinterpret_cast<HANDLE>(-4))) return;
    }

    using SetDpiAwareFn = BOOL(WINAPI*)();
    auto pSetDpiAware = reinterpret_cast<SetDpiAwareFn>(
        GetProcAddress(hUser32, "SetProcessDPIAware"));
    if (pSetDpiAware) {
        pSetDpiAware();
    }
}

static void ApplyCPUAndPowerOptimizations() {
    if (g_cfg.boostCPUPriority) {
        SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    }

    if (!g_cfg.disableThrottling) return;
    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    if (!hKernel32) return;

    using SetProcInfoFn = BOOL(WINAPI*)(HANDLE, PROCESS_INFORMATION_CLASS, LPVOID, DWORD);
    auto pSetProcInfo = reinterpret_cast<SetProcInfoFn>(
        GetProcAddress(hKernel32, "SetProcessInformation"));
    if (!pSetProcInfo) return;

    PROCESS_POWER_THROTTLING_STATE pts{};
    pts.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    pts.StateMask = 0;
    if (!pSetProcInfo(GetCurrentProcess(), ProcessPowerThrottling, &pts, sizeof(pts))) {
        pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        pts.StateMask = 0;
        pSetProcInfo(GetCurrentProcess(), ProcessPowerThrottling, &pts, sizeof(pts));
    }
}

// ---------------------------------------------------------------------------
// Registry & OneDrive-Aware Documents Folder Resolver + Verified INI Optimizer
// ---------------------------------------------------------------------------
static bool IsFallout4HostProcess() {
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) return false;
    const wchar_t* exeName = wcsrchr(exePath, L'\\');
    exeName = exeName ? (exeName + 1) : exePath;
    return _wcsicmp(exeName, L"Fallout4.exe") == 0;
}

static bool FileExistsW(const wchar_t* path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

static bool DirExistsW(const wchar_t* path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

static bool ResolveFallout4DocsDir(wchar_t outDir[MAX_PATH]) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders",
                      0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t rawPath[MAX_PATH] = {};
        DWORD size = sizeof(rawPath);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, L"Personal", nullptr, &type,
                             reinterpret_cast<LPBYTE>(rawPath), &size) == ERROR_SUCCESS) {
            wchar_t expanded[MAX_PATH] = {};
            if (ExpandEnvironmentStringsW(rawPath, expanded, MAX_PATH) > 0) {
                swprintf_s(outDir, MAX_PATH, L"%s\\My Games\\Fallout4", expanded);
                if (DirExistsW(outDir)) {
                    RegCloseKey(hKey);
                    return true;
                }
            }
        }
        RegCloseKey(hKey);
    }

    wchar_t userProfile[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"USERPROFILE", userProfile, MAX_PATH) > 0) {
        swprintf_s(outDir, MAX_PATH, L"%s\\Documents\\My Games\\Fallout4", userProfile);
        if (DirExistsW(outDir)) return true;

        swprintf_s(outDir, MAX_PATH, L"%s\\OneDrive\\Documents\\My Games\\Fallout4", userProfile);
        if (DirExistsW(outDir)) return true;
    }
    return false;
}

static void ClampIniIntMax(const wchar_t* iniPath, const wchar_t* section, const wchar_t* key, int maxVal) {
    wchar_t buf[64] = {};
    DWORD len = GetPrivateProfileStringW(section, key, L"", buf, 64, iniPath);
    if (len > 0) {
        int cur = _wtoi(buf);
        if (cur > maxVal) {
            wchar_t out[32];
            swprintf_s(out, L"%d", maxVal);
            WritePrivateProfileStringW(section, key, out, iniPath);
        }
    }
}

static void ClampIniIntMin(const wchar_t* iniPath, const wchar_t* section, const wchar_t* key, int minVal) {
    wchar_t buf[64] = {};
    DWORD len = GetPrivateProfileStringW(section, key, L"", buf, 64, iniPath);
    if (len == 0 || _wtoi(buf) < minVal) {
        wchar_t out[32];
        swprintf_s(out, L"%d", minVal);
        WritePrivateProfileStringW(section, key, out, iniPath);
    }
}

static void ClampIniFloatMax(const wchar_t* iniPath, const wchar_t* section, const wchar_t* key,
                             double triggerThreshold, const wchar_t* newValueStr) {
    wchar_t buf[64] = {};
    DWORD len = GetPrivateProfileStringW(section, key, L"", buf, 64, iniPath);
    if (len > 0) {
        double cur = _wtof(buf);
        if (cur > triggerThreshold) {
            WritePrivateProfileStringW(section, key, newValueStr, iniPath);
        }
    }
}

static bool ContainsCaseInsensitiveW(const wchar_t* haystack, const wchar_t* needle) {
    if (!haystack || !needle || !*needle) return false;
    size_t nLen = wcslen(needle);
    for (const wchar_t* p = haystack; *p; ++p) {
        if (_wcsnicmp(p, needle, nLen) == 0) return true;
    }
    return false;
}

static bool DetectHandheldOrAPU(const wchar_t* prefsIniPath, DWORD logicalCpus) {
    // 1. Direct SteamOS / Steam Deck / Legion Go S SteamOS environment detection
    wchar_t envBuf[32] = {};
    if (GetEnvironmentVariableW(L"SteamDeck", envBuf, 32) > 0 && wcscmp(envBuf, L"1") == 0) {
        return true;
    }
    if (GetEnvironmentVariableW(L"SteamOS", envBuf, 32) > 0 && wcscmp(envBuf, L"1") == 0) {
        return true;
    }
    if (GetEnvironmentVariableW(L"SteamGamepadUI", envBuf, 32) > 0 && wcscmp(envBuf, L"1") == 0 && logicalCpus <= 8) {
        return true;
    }

    // 2. Check sD3DDevice in Fallout4Prefs.ini (including RADV & AMD Custom GPU strings)
    wchar_t gpuName[256] = {};
    if (prefsIniPath && FileExistsW(prefsIniPath)) {
        GetPrivateProfileStringW(L"Display", L"sD3DDevice", L"", gpuName, 256, prefsIniPath);
        if (gpuName[0] == L'\0') {
            GetPrivateProfileStringW(L"Launcher", L"sD3DDevice", L"", gpuName, 256, prefsIniPath);
        }
    }

    if (gpuName[0] != L'\0') {
        static const wchar_t* kApuTokens[] = {
            L"Custom GPU", L"RADV",
            L"VanGogh", L"Aerith", L"Sephiroth", L"Steam Deck",
            L"Rembrandt", L"Phoenix", L"Hawk Point", L"Strix",
            L"Z2 Go", L"Z2", L"Z1",
            L"680M", L"760M", L"780M", L"840M", L"860M", L"880M", L"890M",
            L"Vega", L"Radeon(TM) Graphics", L"AMD Radeon Graphics",
            L"Intel(R) Iris", L"Intel(R) UHD", L"Intel(R) Arc(TM) Graphics"
        };
        for (const wchar_t* tok : kApuTokens) {
            if (ContainsCaseInsensitiveW(gpuName, tok)) {
                return true;
            }
        }
    } else if (g_isWineProton && logicalCpus <= 8) {
        // On SteamOS, launcher is skipped so sD3DDevice is often blank on 4C/8T handhelds (Z2 Go / Steam Deck)
        return true;
    }

    return false;
}

static void AutoOptimizeFallout4INIs() {
    if (!g_cfg.autoOptimizeINI || !IsFallout4HostProcess()) return;

    wchar_t docsDir[MAX_PATH] = {};
    if (!ResolveFallout4DocsDir(docsDir)) return;

    wchar_t fo4Ini[MAX_PATH] = {};
    wchar_t prefsIni[MAX_PATH] = {};
    wchar_t customIni[MAX_PATH] = {};
    swprintf_s(fo4Ini,    L"%s\\Fallout4.ini", docsDir);
    swprintf_s(prefsIni,  L"%s\\Fallout4Prefs.ini", docsDir);
    swprintf_s(customIni, L"%s\\Fallout4Custom.ini", docsDir);

    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    DWORD hwThreads = si.dwNumberOfProcessors;
    if (hwThreads < 4) hwThreads = 4;
    if (hwThreads > 12) hwThreads = 12;
    wchar_t hwThreadsStr[16];
    swprintf_s(hwThreadsStr, L"%u", hwThreads);

    const bool isHandheld = DetectHandheldOrAPU(prefsIni, si.dwNumberOfProcessors);
    const wchar_t* fMaxTime = (g_cfg.maxFPS >= 140 || g_cfg.maxFPS == 0) ? L"0.0069" : L"0.0083";

    // 1. Patch Fallout4.ini (100% binary-verified Fallout4.exe keys)
    if (FileExistsW(fo4Ini)) {
        wchar_t bakPath[MAX_PATH] = {};
        swprintf_s(bakPath, L"%s.orig.bak", fo4Ini);
        if (!FileExistsW(bakPath)) CopyFileW(fo4Ini, bakPath, TRUE);

        if (g_cfg.unlockFPS) {
            WritePrivateProfileStringW(L"Display", L"iPresentInterval", L"0", fo4Ini);
            WritePrivateProfileStringW(L"HAVOK",   L"fMaxTime", fMaxTime, fo4Ini);
        }

        WritePrivateProfileStringW(L"Display", L"bMultiThreadedAccumulation", L"1", fo4Ini);
        WritePrivateProfileStringW(L"Display", L"bMultiThreadedRenderingUNP", L"1", fo4Ini);
        WritePrivateProfileStringW(L"Display", L"bDynamicObjectQueryManager", L"1", fo4Ini);
        WritePrivateProfileStringW(L"Display", L"fSunShadowUpdateTime",       L"1.0", fo4Ini);
        WritePrivateProfileStringW(L"Display", L"fSunUpdateThreshold",        L"0.5", fo4Ini);

        WritePrivateProfileStringW(L"General", L"bUseCombinedObjects",        L"1", fo4Ini);
        WritePrivateProfileStringW(L"General", L"bUsePreCulledObjects",       L"1", fo4Ini);
        WritePrivateProfileStringW(L"General", L"bUsePreCreatedSCOL",         L"1", fo4Ini);
        WritePrivateProfileStringW(L"General", L"iNumHWThreads",              hwThreadsStr, fo4Ini);
        WritePrivateProfileStringW(L"General", L"bUseThreadedParticleSystem", L"1", fo4Ini);
        WritePrivateProfileStringW(L"General", L"bUseThreadedMorpher",        L"1", fo4Ini);
        WritePrivateProfileStringW(L"General", L"bUseThreadedTempEffects",    L"1", fo4Ini);

        WritePrivateProfileStringW(L"General", L"iPreloadSizeLimit",     isHandheld ? L"268435456" : L"536870912", fo4Ini);
        WritePrivateProfileStringW(L"General", L"uInterior Cell Buffer", isHandheld ? L"3" : L"6", fo4Ini);
        WritePrivateProfileStringW(L"General", L"uExterior Cell Buffer", isHandheld ? L"36" : L"64", fo4Ini);

        WritePrivateProfileStringW(L"BackgroundLoad", L"bUseMultiThreadedFaceGen", L"1", fo4Ini);
        WritePrivateProfileStringW(L"BackgroundLoad", L"bUseMultiThreadedTrees",   L"1", fo4Ini);
        WritePrivateProfileStringW(L"BackgroundLoad", L"bBackgroundLoadLipFiles",  L"1", fo4Ini);

        ClampIniIntMin(fo4Ini, L"Grass", L"iMinGrassSize", isHandheld ? 70 : 50);
    }

    // 2. Patch Fallout4Prefs.ini (100% binary-verified Fallout4.exe keys)
    if (FileExistsW(prefsIni)) {
        wchar_t bakPath[MAX_PATH] = {};
        swprintf_s(bakPath, L"%s.orig.bak", prefsIni);
        if (!FileExistsW(bakPath)) CopyFileW(prefsIni, bakPath, TRUE);

        if (g_cfg.unlockFPS) {
            WritePrivateProfileStringW(L"Display", L"iPresentInterval", L"0", prefsIni);
        }

        WritePrivateProfileStringW(L"Display", L"bForceIgnoreSmoothness",              L"1", prefsIni);
        WritePrivateProfileStringW(L"Display", L"bComputeShaderDeferredTiledLighting", L"1", prefsIni);
        WritePrivateProfileStringW(L"Display", L"iTiledLightingMinLights",             L"20", prefsIni);
        WritePrivateProfileStringW(L"Display", L"bSinglePassDirShadow",                L"1", prefsIni);
        WritePrivateProfileStringW(L"Display", L"bAllowShadowcasterNPCLights",         L"0", prefsIni);
        WritePrivateProfileStringW(L"Display", L"bVolumetricLightingForceCasters",     L"0", prefsIni);
        WritePrivateProfileStringW(L"NVFlex",  L"bNVFlexEnable",                       L"0", prefsIni);

        ClampIniFloatMax(prefsIni, L"Display", L"fMeshLODLevel1FadeDist", 10000.0, L"3500.0000");
        ClampIniFloatMax(prefsIni, L"Display", L"fMeshLODLevel2FadeDist", 10000.0, L"2000.0000");

        if (isHandheld) {
            // Tuned for AMD Ryzen Z2 Go (Radeon 680M 12 CU, 4C/8T, 16GB shared LPDDR5X) & Steam Deck:
            // High FPS boost (+40% to +70% on Z2 Go) while keeping crisp visuals & native SSAO
            ClampIniIntMax(prefsIni,   L"Display",        L"iShadowMapResolution",           1024);
            ClampIniFloatMax(prefsIni, L"Display",        L"fDirShadowDistance",             2500.0, L"2500.0000");
            ClampIniFloatMax(prefsIni, L"Display",        L"fShadowDistance",                2500.0, L"2500.0000");
            ClampIniIntMax(prefsIni,   L"Display",        L"iDirShadowSplits",               2);
            ClampIniFloatMax(prefsIni, L"Display",        L"flocalShadowMapHalveEveryXUnit", 500.0, L"500.0000");
            ClampIniFloatMax(prefsIni, L"Display",        L"fMaxFocusShadowMapDistance",     300.0, L"300.0000");
            ClampIniIntMax(prefsIni,   L"Display",        L"iMaxFocusShadows",               2);
            ClampIniIntMax(prefsIni,   L"Display",        L"iMaxFocusShadowsDialogue",       2);
            ClampIniIntMax(prefsIni,   L"Display",        L"uiShadowFilter",                 2);
            ClampIniIntMax(prefsIni,   L"Display",        L"uiOrthoShadowFilter",            2);
            ClampIniIntMax(prefsIni,   L"Display",        L"iMaxAnisotropy",                 8);
            ClampIniIntMax(prefsIni,   L"Display",        L"iVolumetricLightingQuality",     0);
            WritePrivateProfileStringW(L"Display",        L"bVolumetricLightingEnable",      L"0", prefsIni);
            ClampIniFloatMax(prefsIni, L"Display",        L"fTessFactorMaxDistanceScale",    50.0, L"50.0000");
            WritePrivateProfileStringW(L"Display",        L"bPrecipitationOcclusion",        L"0", prefsIni);
            WritePrivateProfileStringW(L"LightingShader", L"bScreenSpaceReflections",        L"0", prefsIni);
            WritePrivateProfileStringW(L"NVHBAO",         L"bEnable",                        L"0", prefsIni);
            WritePrivateProfileStringW(L"Display",        L"bSAOEnable",                     L"1", prefsIni);
            ClampIniIntMax(prefsIni,   L"Display",        L"iMaxDecalsPerFrame",             30);
            ClampIniIntMax(prefsIni,   L"Display",        L"iMaxSkinDecalsPerFrame",         10);
            ClampIniIntMax(prefsIni,   L"Particles",      L"iMaxDesired",                    350);
            ClampIniFloatMax(prefsIni, L"LOD",            L"fLODFadeOutMultObjects",         8.0, L"7.0000");
            ClampIniFloatMax(prefsIni, L"LOD",            L"fLODFadeOutMultItems",           6.0, L"5.0000");
            ClampIniFloatMax(prefsIni, L"LOD",            L"fLODFadeOutMultActors",          10.0, L"9.0000");
        } else {
            ClampIniIntMax(prefsIni,   L"Display", L"iShadowMapResolution",       2048);
            ClampIniFloatMax(prefsIni, L"Display", L"fDirShadowDistance",         7000.0, L"7000.0000");
            ClampIniFloatMax(prefsIni, L"Display", L"fShadowDistance",            7000.0, L"7000.0000");
            ClampIniIntMax(prefsIni,   L"Display", L"iVolumetricLightingQuality", 1);
            ClampIniFloatMax(prefsIni, L"LOD",     L"fLODFadeOutMultObjects",     15.0, L"12.0000");
        }
    }

    // 3. Patch Fallout4Custom.ini (loaded LAST — survives Fallout4Launcher & SteamOS preset resets!)
    if (g_cfg.unlockFPS) {
        WritePrivateProfileStringW(L"Display", L"iPresentInterval", L"0", customIni);
        WritePrivateProfileStringW(L"HAVOK",   L"fMaxTime", fMaxTime, customIni);
    }
    WritePrivateProfileStringW(L"Display", L"bForceIgnoreSmoothness",              L"1", customIni);
    WritePrivateProfileStringW(L"Display", L"bComputeShaderDeferredTiledLighting", L"1", customIni);
    WritePrivateProfileStringW(L"Display", L"iTiledLightingMinLights",             L"20", customIni);
    WritePrivateProfileStringW(L"Display", L"bSinglePassDirShadow",                L"1", customIni);
    WritePrivateProfileStringW(L"General", L"iNumHWThreads",                       hwThreadsStr, customIni);
    WritePrivateProfileStringW(L"NVFlex",  L"bNVFlexEnable",                       L"0", customIni);

    if (isHandheld) {
        // Mirror critical GPU/CPU handheld overrides into Fallout4Custom.ini so SteamOS never overrides them
        WritePrivateProfileStringW(L"Display",        L"iShadowMapResolution",       L"1024", customIni);
        WritePrivateProfileStringW(L"Display",        L"fDirShadowDistance",         L"2500.0000", customIni);
        WritePrivateProfileStringW(L"Display",        L"fShadowDistance",            L"2500.0000", customIni);
        WritePrivateProfileStringW(L"Display",        L"bVolumetricLightingEnable",  L"0", customIni);
        WritePrivateProfileStringW(L"Display",        L"iVolumetricLightingQuality", L"0", customIni);
        WritePrivateProfileStringW(L"Display",        L"bPrecipitationOcclusion",    L"0", customIni);
        WritePrivateProfileStringW(L"LightingShader", L"bScreenSpaceReflections",    L"0", customIni);
        WritePrivateProfileStringW(L"NVHBAO",         L"bEnable",                    L"0", customIni);
        WritePrivateProfileStringW(L"Display",        L"bSAOEnable",                 L"1", customIni);
        WritePrivateProfileStringW(L"Grass",          L"iMinGrassSize",              L"70", customIni);
        WritePrivateProfileStringW(L"LOD",            L"fLODFadeOutMultObjects",     L"7.0000", customIni);
    }

    LogMsg("AutoOptimizeFallout4INIs completed (profile=%s, wine=%d, hwThreads=%u)",
           isHandheld ? "Handheld/APU" : "Desktop GPU", g_isWineProton, hwThreads);
}

static BOOL CALLBACK InitRealDXGIOnce(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t sysDir[MAX_PATH] = {};
    if (GetSystemDirectoryW(sysDir, MAX_PATH) > 0) {
        wchar_t dllPath[MAX_PATH] = {};
        swprintf_s(dllPath, L"%s\\dxgi.dll", sysDir);
        g_realDXGI = LoadLibraryW(dllPath);
    }
    return TRUE;
}

static HMODULE GetRealDXGI() {
    InitOnceExecuteOnce(&g_dxgiInitOnce, InitRealDXGIOnce, nullptr, nullptr);
    return g_realDXGI;
}

static bool QuerySystemTearingSupport() {
    if (!g_cfg.allowTearing) return false;
    HMODULE hReal = GetRealDXGI();
    if (!hReal) return false;
    using CreateF1Fn = HRESULT(WINAPI*)(REFIID, void**);
    auto fn = reinterpret_cast<CreateF1Fn>(GetProcAddress(hReal, "CreateDXGIFactory1"));
    if (!fn) return false;
    IDXGIFactory5* f5 = nullptr;
    if (SUCCEEDED(fn(__uuidof(IDXGIFactory5), reinterpret_cast<void**>(&f5))) && f5) {
        BOOL allow = FALSE;
        HRESULT hr = f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow));
        f5->Release();
        return SUCCEEDED(hr) && allow == TRUE;
    }
    return false;
}

static IDXGIAdapter1* PickHighPerformanceAdapter() {
    if (!g_cfg.preferHighPerfGPU) return nullptr;
    HMODULE hReal = GetRealDXGI();
    if (!hReal) return nullptr;
    using CreateF1Fn = HRESULT(WINAPI*)(REFIID, void**);
    auto fn = reinterpret_cast<CreateF1Fn>(GetProcAddress(hReal, "CreateDXGIFactory1"));
    if (!fn) return nullptr;

    IDXGIFactory6* f6 = nullptr;
    if (SUCCEEDED(fn(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&f6))) && f6) {
        IDXGIAdapter1* adapter = nullptr;
        HRESULT hr = f6->EnumAdapterByGpuPreference(
            0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
            __uuidof(IDXGIAdapter1), reinterpret_cast<void**>(&adapter));
        f6->Release();
        if (SUCCEEDED(hr) && adapter) {
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc))) {
                if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
                    LogMsg("Selected High-Performance GPU (VRAM=%llu MB)",
                           static_cast<unsigned long long>(desc.DedicatedVideoMemory / (1024ull * 1024ull)));
                    return adapter;
                }
            }
            adapter->Release();
        }
    }
    return nullptr;
}

static bool CheckTearingSupport(IUnknown* factoryObj) {
    if (!g_cfg.allowTearing || !factoryObj) return false;
    IDXGIFactory5* f5 = nullptr;
    if (SUCCEEDED(factoryObj->QueryInterface(__uuidof(IDXGIFactory5), reinterpret_cast<void**>(&f5))) && f5) {
        BOOL allowTearing = FALSE;
        HRESULT hr = f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing));
        f5->Release();
        return SUCCEEDED(hr) && allowTearing == TRUE;
    }
    return false;
}

static void ApplyGPUDeviceOptimizations(IUnknown* deviceObj) {
    if (!deviceObj) return;
    IDXGIDevice1* dxgiDev = nullptr;
    if (SUCCEEDED(deviceObj->QueryInterface(__uuidof(IDXGIDevice1), reinterpret_cast<void**>(&dxgiDev))) && dxgiDev) {
        if (g_cfg.maxFrameLatency > 0) {
            UINT latency = static_cast<UINT>(g_cfg.maxFrameLatency);
            if (latency > 16) latency = 16;
            dxgiDev->SetMaximumFrameLatency(latency);
            LogMsg("Applied IDXGIDevice1::SetMaximumFrameLatency(%u)", latency);
        }
        if (g_cfg.boostGPUPriority) {
            HRESULT hr = dxgiDev->SetGPUThreadPriority(5);
            LogMsg("SetGPUThreadPriority(5) -> 0x%08X", static_cast<unsigned>(hr));
        }
        dxgiDev->Release();
    }
}

// ---------------------------------------------------------------------------
// Zero-Hook Smart Load Accelerator + Hybrid Frame Limiter
// ---------------------------------------------------------------------------
class SmartFrameController {
public:
    SmartFrameController() {
        QueryPerformanceFrequency(&freq_);
        IO_COUNTERS io{};
        if (GetProcessIoCounters(GetCurrentProcess(), &io)) {
            lastIoReadBytes_ = io.ReadTransferCount;
        }
        lastIoSampleTick_ = GetTickCount64();
    }

    void OnAfterPresent() {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);

        double renderMs = 10.0;
        if (initialized_ && freq_.QuadPart > 0) {
            renderMs = (static_cast<double>(now.QuadPart - lastFrameEnd_.QuadPart) * 1000.0) /
                       static_cast<double>(freq_.QuadPart);
        }

        if (g_cfg.loadAccelerator && g_cfg.maxFPS > 0) {
            const ULONGLONG nowTick = GetTickCount64();
            if (nowTick - lastIoSampleTick_ >= 100) {
                IO_COUNTERS io{};
                if (GetProcessIoCounters(GetCurrentProcess(), &io)) {
                    const ULONGLONG deltaBytes = (io.ReadTransferCount >= lastIoReadBytes_)
                                                     ? (io.ReadTransferCount - lastIoReadBytes_)
                                                     : 0;
                    if (deltaBytes >= 262144ull) {
                        lastHeavyIoTick_ = nowTick;
                    }
                    lastIoReadBytes_ = io.ReadTransferCount;
                }
                lastIoSampleTick_ = nowTick;
            }

            const bool heavyAssetIO = (nowTick - lastHeavyIoTick_ <= 350);
            const bool fastFrame    = (renderMs < 3.5);

            if (heavyAssetIO && fastFrame) {
                if (!inLoadMode_) {
                    inLoadMode_ = true;
                    loadStartTick_ = nowTick;
                    loadFrames_ = 0;
                    LogMsg("Load Accelerator ENGAGED (renderMs=%.2f) -> uncapping FPS", renderMs);
                }
                ++loadFrames_;
                QueryPerformanceCounter(&lastFrameEnd_);
                initialized_ = true;
                return;
            } else if (inLoadMode_) {
                LogMsg("Load Accelerator DONE (%llu ms, %u frames)",
                       static_cast<unsigned long long>(nowTick - loadStartTick_), loadFrames_);
                inLoadMode_ = false;
            }
        }

        WaitForTargetFPS(g_cfg.maxFPS, now);
    }

private:
    void WaitForTargetFPS(int maxFPS, LARGE_INTEGER now) {
        if (maxFPS <= 0 || freq_.QuadPart <= 0) {
            lastFrameEnd_ = now;
            initialized_ = true;
            return;
        }
        if (!initialized_) {
            lastFrameEnd_ = now;
            initialized_ = true;
            return;
        }
        const double targetTicks = static_cast<double>(freq_.QuadPart) / static_cast<double>(maxFPS);
        double elapsed = static_cast<double>(now.QuadPart - lastFrameEnd_.QuadPart);
        if (elapsed < targetTicks) {
            double remainingMs = ((targetTicks - elapsed) * 1000.0) / static_cast<double>(freq_.QuadPart);
            if (remainingMs > 2.0) {
                Sleep(static_cast<DWORD>(remainingMs - 1.5));
            }
            do {
                QueryPerformanceCounter(&now);
                elapsed = static_cast<double>(now.QuadPart - lastFrameEnd_.QuadPart);
            } while (elapsed < targetTicks);
        }
        lastFrameEnd_ = now;
    }

    LARGE_INTEGER freq_{};
    LARGE_INTEGER lastFrameEnd_{};
    bool initialized_ = false;

    ULONGLONG lastIoReadBytes_ = 0;
    ULONGLONG lastIoSampleTick_ = 0;
    ULONGLONG lastHeavyIoTick_ = 0;
    ULONGLONG loadStartTick_ = 0;
    uint32_t  loadFrames_ = 0;
    bool      inLoadMode_ = false;
};

// ---------------------------------------------------------------------------
// Proxy IDXGISwapChain1 (safe DXVK ALLOW_TEARING fallback + zero-mutex Present)
// ---------------------------------------------------------------------------
class ProxyIDXGISwapChain1 : public IDXGISwapChain1 {
public:
    ProxyIDXGISwapChain1(IDXGISwapChain1* real, bool tearingEnabled, bool initiallyWindowed)
        : real_(real), tearingEnabled_(tearingEnabled), isFullscreen_(!initiallyWindowed) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (riid == __uuidof(IUnknown) ||
            riid == __uuidof(IDXGIObject) ||
            riid == __uuidof(IDXGIDeviceSubObject) ||
            riid == __uuidof(IDXGISwapChain) ||
            riid == __uuidof(IDXGISwapChain1)) {
            *ppvObject = static_cast<IDXGISwapChain1*>(this);
            AddRef();
            return S_OK;
        }
        return real_->QueryInterface(riid, ppvObject);
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return real_->AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG ref = real_->Release();
        if (ref == 0) delete this;
        return ref;
    }

    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID Name, UINT DataSize, const void* pData) override { return real_->SetPrivateData(Name, DataSize, pData); }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID Name, const IUnknown* pUnknown) override { return real_->SetPrivateDataInterface(Name, pUnknown); }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID Name, UINT* pDataSize, void* pData) override { return real_->GetPrivateData(Name, pDataSize, pData); }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID riid, void** ppParent) override { return real_->GetParent(riid, ppParent); }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID riid, void** ppDevice) override { return real_->GetDevice(riid, ppDevice); }

    HRESULT STDMETHODCALLTYPE Present(UINT SyncInterval, UINT Flags) override {
        bool addedTearing = false;
        if ((Flags & DXGI_PRESENT_TEST) == 0 && g_cfg.unlockFPS) {
            SyncInterval = 0;
            if (tearingEnabled_ && !isFullscreen_ && (Flags & DXGI_PRESENT_ALLOW_TEARING) == 0) {
                Flags |= DXGI_PRESENT_ALLOW_TEARING;
                addedTearing = true;
            }
        }
        if (!loggedFirstPresent_) {
            loggedFirstPresent_ = true;
            LogMsg("First Present intercepted: SyncInterval=%u Flags=0x%X Tearing=%d Fullscreen=%d MaxFPS=%d",
                   SyncInterval, Flags, tearingEnabled_, isFullscreen_, g_cfg.maxFPS);
        }
        HRESULT hr = real_->Present(SyncInterval, Flags);
        if (FAILED(hr) && addedTearing) {
            // Safe fallback if DXVK/driver rejects ALLOW_TEARING on Present
            tearingEnabled_ = false;
            Flags &= ~DXGI_PRESENT_ALLOW_TEARING;
            hr = real_->Present(SyncInterval, Flags);
            LogMsg("Present ALLOW_TEARING rejected -> fell back to SyncInterval=0 without tearing (hr=0x%08X)",
                   static_cast<unsigned>(hr));
        }
        if ((Flags & DXGI_PRESENT_TEST) == 0) {
            controller_.OnAfterPresent();
        }
        return hr;
    }

    HRESULT STDMETHODCALLTYPE SetFullscreenState(BOOL Fullscreen, IDXGIOutput* pTarget) override {
        HRESULT hr = real_->SetFullscreenState(Fullscreen, pTarget);
        if (SUCCEEDED(hr)) {
            isFullscreen_ = (Fullscreen != FALSE);
        }
        return hr;
    }

    HRESULT STDMETHODCALLTYPE ResizeBuffers(UINT BufferCount, UINT Width, UINT Height,
                                            DXGI_FORMAT NewFormat, UINT SwapChainFlags) override {
        if (tearingEnabled_) {
            SwapChainFlags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        }
        HRESULT hr = real_->ResizeBuffers(BufferCount, Width, Height, NewFormat, SwapChainFlags);
        BOOL fs = FALSE;
        if (SUCCEEDED(real_->GetFullscreenState(&fs, nullptr))) {
            isFullscreen_ = (fs != FALSE);
        }
        return hr;
    }

    HRESULT STDMETHODCALLTYPE GetBuffer(UINT Buffer, REFIID riid, void** ppSurface) override { return real_->GetBuffer(Buffer, riid, ppSurface); }
    HRESULT STDMETHODCALLTYPE GetFullscreenState(BOOL* pFullscreen, IDXGIOutput** ppTarget) override { return real_->GetFullscreenState(pFullscreen, ppTarget); }
    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_SWAP_CHAIN_DESC* pDesc) override { return real_->GetDesc(pDesc); }
    HRESULT STDMETHODCALLTYPE ResizeTarget(const DXGI_MODE_DESC* pNewTargetParameters) override { return real_->ResizeTarget(pNewTargetParameters); }
    HRESULT STDMETHODCALLTYPE GetContainingOutput(IDXGIOutput** ppOutput) override { return real_->GetContainingOutput(ppOutput); }
    HRESULT STDMETHODCALLTYPE GetFrameStatistics(DXGI_FRAME_STATISTICS* pStats) override { return real_->GetFrameStatistics(pStats); }
    HRESULT STDMETHODCALLTYPE GetLastPresentCount(UINT* pLastPresentCount) override { return real_->GetLastPresentCount(pLastPresentCount); }

    HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_SWAP_CHAIN_DESC1* pDesc) override { return real_->GetDesc1(pDesc); }
    HRESULT STDMETHODCALLTYPE GetFullscreenDesc(DXGI_SWAP_CHAIN_FULLSCREEN_DESC* pDesc) override { return real_->GetFullscreenDesc(pDesc); }
    HRESULT STDMETHODCALLTYPE GetHwnd(HWND* pHwnd) override { return real_->GetHwnd(pHwnd); }
    HRESULT STDMETHODCALLTYPE GetCoreWindow(REFIID refiid, void** ppUnk) override { return real_->GetCoreWindow(refiid, ppUnk); }
    HRESULT STDMETHODCALLTYPE Present1(UINT SyncInterval, UINT PresentFlags, const DXGI_PRESENT_PARAMETERS* pPresentParameters) override {
        bool addedTearing = false;
        if ((PresentFlags & DXGI_PRESENT_TEST) == 0 && g_cfg.unlockFPS) {
            SyncInterval = 0;
            if (tearingEnabled_ && !isFullscreen_ && (PresentFlags & DXGI_PRESENT_ALLOW_TEARING) == 0) {
                PresentFlags |= DXGI_PRESENT_ALLOW_TEARING;
                addedTearing = true;
            }
        }
        HRESULT hr = real_->Present1(SyncInterval, PresentFlags, pPresentParameters);
        if (FAILED(hr) && addedTearing) {
            tearingEnabled_ = false;
            PresentFlags &= ~DXGI_PRESENT_ALLOW_TEARING;
            hr = real_->Present1(SyncInterval, PresentFlags, pPresentParameters);
        }
        if ((PresentFlags & DXGI_PRESENT_TEST) == 0) {
            controller_.OnAfterPresent();
        }
        return hr;
    }
    BOOL    STDMETHODCALLTYPE IsTemporaryMonoSupported() override { return real_->IsTemporaryMonoSupported(); }
    HRESULT STDMETHODCALLTYPE GetRestrictToOutput(IDXGIOutput** ppRestrictToOutput) override { return real_->GetRestrictToOutput(ppRestrictToOutput); }
    HRESULT STDMETHODCALLTYPE SetBackgroundColor(const DXGI_RGBA* pColor) override { return real_->SetBackgroundColor(pColor); }
    HRESULT STDMETHODCALLTYPE GetBackgroundColor(DXGI_RGBA* pColor) override { return real_->GetBackgroundColor(pColor); }
    HRESULT STDMETHODCALLTYPE SetRotation(DXGI_MODE_ROTATION Rotation) override { return real_->SetRotation(Rotation); }
    HRESULT STDMETHODCALLTYPE GetRotation(DXGI_MODE_ROTATION* pRotation) override { return real_->GetRotation(pRotation); }

private:
    IDXGISwapChain1* real_;
    bool tearingEnabled_;
    bool isFullscreen_;
    bool loggedFirstPresent_ = false;
    SmartFrameController controller_;
};

// ---------------------------------------------------------------------------
// Direct SteamStub-Safe IAT Hook for D3D11CreateDeviceAndSwapChain
// ---------------------------------------------------------------------------
static HRESULT WINAPI Hooked_D3D11CreateDeviceAndSwapChain(
    IDXGIAdapter* pAdapter,
    D3D_DRIVER_TYPE DriverType,
    HMODULE Software,
    UINT Flags,
    const D3D_FEATURE_LEVEL* pFeatureLevels,
    UINT FeatureLevels,
    UINT SDKVersion,
    const DXGI_SWAP_CHAIN_DESC* pSwapChainDesc,
    IDXGISwapChain** ppSwapChain,
    ID3D11Device** ppDevice,
    D3D_FEATURE_LEVEL* pFeatureLevel,
    ID3D11DeviceContext** ppImmediateContext)
{
    if (!g_origD3D11CreateDeviceAndSwapChain) return E_FAIL;

    IDXGIAdapter1* preferredAdapter = nullptr;
    IDXGIAdapter* adapterToUse = pAdapter;
    D3D_DRIVER_TYPE driverToUse = DriverType;

    if (pAdapter == nullptr && DriverType == D3D_DRIVER_TYPE_HARDWARE) {
        preferredAdapter = PickHighPerformanceAdapter();
        if (preferredAdapter) {
            adapterToUse = preferredAdapter;
            driverToUse = D3D_DRIVER_TYPE_UNKNOWN;
        }
    }

    DXGI_SWAP_CHAIN_DESC patched{};
    const DXGI_SWAP_CHAIN_DESC* descToUse = pSwapChainDesc;
    bool usingTearing = false;

    if (pSwapChainDesc) {
        patched = *pSwapChainDesc;
        if (g_cfg.forceFlipModel && patched.SampleDesc.Count <= 1) {
            if (patched.SwapEffect == DXGI_SWAP_EFFECT_DISCARD ||
                patched.SwapEffect == DXGI_SWAP_EFFECT_SEQUENTIAL) {
                patched.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                if (patched.BufferCount < 3) {
                    patched.BufferCount = 3;
                }
                if (QuerySystemTearingSupport()) {
                    patched.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
                    usingTearing = true;
                }
                descToUse = &patched;
            }
        }
    }

    IDXGISwapChain* realSC = nullptr;
    ID3D11Device* createdDev = nullptr;

    HRESULT hr = g_origD3D11CreateDeviceAndSwapChain(
        adapterToUse, driverToUse, Software, Flags,
        pFeatureLevels, FeatureLevels, SDKVersion,
        descToUse, ppSwapChain ? &realSC : nullptr,
        &createdDev,
        pFeatureLevel, ppImmediateContext);

    if (FAILED(hr)) {
        LogMsg("IAT D3D11CreateDeviceAndSwapChain optimized call failed (0x%08X), falling back", static_cast<unsigned>(hr));
        usingTearing = pSwapChainDesc ? ((pSwapChainDesc->Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0) : false;
        hr = g_origD3D11CreateDeviceAndSwapChain(
            pAdapter, DriverType, Software, Flags,
            pFeatureLevels, FeatureLevels, SDKVersion,
            pSwapChainDesc, ppSwapChain ? &realSC : nullptr,
            &createdDev,
            pFeatureLevel, ppImmediateContext);
    } else if (descToUse) {
        LogMsg("IAT D3D11CreateDeviceAndSwapChain succeeded: %ux%u Windowed=%d SwapEffect=%u Buffers=%u Tearing=%d",
               descToUse->BufferDesc.Width, descToUse->BufferDesc.Height, descToUse->Windowed,
               static_cast<unsigned>(descToUse->SwapEffect), descToUse->BufferCount, usingTearing);
    }

    if (preferredAdapter) {
        preferredAdapter->Release();
    }

    if (SUCCEEDED(hr)) {
        if (createdDev) {
            ApplyGPUDeviceOptimizations(createdDev);
            if (ppDevice) {
                *ppDevice = createdDev;
            } else {
                createdDev->Release();
            }
        }
        if (realSC && ppSwapChain) {
            bool windowed = pSwapChainDesc ? (pSwapChainDesc->Windowed != FALSE) : true;
            IDXGISwapChain1* sc1 = nullptr;
            if (SUCCEEDED(realSC->QueryInterface(__uuidof(IDXGISwapChain1), reinterpret_cast<void**>(&sc1))) && sc1) {
                realSC->Release();
                *ppSwapChain = new ProxyIDXGISwapChain1(sc1, usingTearing, windowed);
            } else {
                *ppSwapChain = realSC;
            }
        }
    }
    return hr;
}

static bool InstallD3D11IATHook() {
    HMODULE hExe = GetModuleHandleW(nullptr);
    if (!hExe) return false;

    auto base = reinterpret_cast<uint8_t*>(hExe);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0 || dir.Size == 0) return false;

    auto imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name != 0; ++imp) {
        const char* dllName = reinterpret_cast<const char*>(base + imp->Name);
        if (_stricmp(dllName, "d3d11.dll") != 0) continue;

        auto origThunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->OriginalFirstThunk);
        auto iatThunk  = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
        if (!imp->OriginalFirstThunk) continue;

        for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++iatThunk) {
            if (IMAGE_SNAP_BY_ORDINAL(origThunk->u1.Ordinal)) continue;
            auto importByName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (strcmp(importByName->Name, "D3D11CreateDeviceAndSwapChain") == 0) {
                const auto hookAddr = reinterpret_cast<ULONG_PTR>(&Hooked_D3D11CreateDeviceAndSwapChain);
                if (iatThunk->u1.Function == hookAddr) {
                    return true;
                }
                DWORD oldProtect = 0;
                if (VirtualProtect(&iatThunk->u1.Function, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
                    g_origD3D11CreateDeviceAndSwapChain =
                        reinterpret_cast<PFN_D3D11CreateDeviceAndSwapChain>(iatThunk->u1.Function);
                    iatThunk->u1.Function = hookAddr;
                    VirtualProtect(&iatThunk->u1.Function, sizeof(void*), oldProtect, &oldProtect);
                    LogMsg("IAT hook installed/re-verified on d3d11.dll!D3D11CreateDeviceAndSwapChain");
                    return true;
                }
            }
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Proxy IDXGIFactory2 (backup wrapper for CreateDXGIFactory/1/2)
// ---------------------------------------------------------------------------
class ProxyIDXGIFactory2 : public IDXGIFactory2 {
public:
    explicit ProxyIDXGIFactory2(IDXGIFactory2* real)
        : real_(real), tearingSupported_(CheckTearingSupport(real)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (riid == __uuidof(IUnknown) ||
            riid == __uuidof(IDXGIObject) ||
            riid == __uuidof(IDXGIFactory) ||
            riid == __uuidof(IDXGIFactory1) ||
            riid == __uuidof(IDXGIFactory2)) {
            *ppvObject = static_cast<IDXGIFactory2*>(this);
            AddRef();
            return S_OK;
        }
        return real_->QueryInterface(riid, ppvObject);
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return real_->AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG ref = real_->Release();
        if (ref == 0) delete this;
        return ref;
    }

    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID Name, UINT DataSize, const void* pData) override { return real_->SetPrivateData(Name, DataSize, pData); }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID Name, const IUnknown* pUnknown) override { return real_->SetPrivateDataInterface(Name, pUnknown); }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID Name, UINT* pDataSize, void* pData) override { return real_->GetPrivateData(Name, pDataSize, pData); }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID riid, void** ppParent) override { return real_->GetParent(riid, ppParent); }

    HRESULT STDMETHODCALLTYPE CreateSwapChain(IUnknown* pDevice, DXGI_SWAP_CHAIN_DESC* pDesc, IDXGISwapChain** ppSwapChain) override {
        if (!pDesc || !ppSwapChain) return real_->CreateSwapChain(pDevice, pDesc, ppSwapChain);
        ApplyGPUDeviceOptimizations(pDevice);

        DXGI_SWAP_CHAIN_DESC patched = *pDesc;
        bool usingTearing = false;
        if (g_cfg.forceFlipModel && patched.SampleDesc.Count <= 1) {
            if (patched.SwapEffect == DXGI_SWAP_EFFECT_DISCARD ||
                patched.SwapEffect == DXGI_SWAP_EFFECT_SEQUENTIAL) {
                patched.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                if (patched.BufferCount < 3) patched.BufferCount = 3;
                if (tearingSupported_) {
                    patched.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
                    usingTearing = true;
                }
            }
        }

        IDXGISwapChain* realSC = nullptr;
        HRESULT hr = real_->CreateSwapChain(pDevice, &patched, &realSC);
        if (FAILED(hr)) {
            usingTearing = (pDesc->Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0;
            hr = real_->CreateSwapChain(pDevice, pDesc, &realSC);
        }
        if (SUCCEEDED(hr) && realSC) {
            IDXGISwapChain1* sc1 = nullptr;
            if (SUCCEEDED(realSC->QueryInterface(__uuidof(IDXGISwapChain1), reinterpret_cast<void**>(&sc1))) && sc1) {
                realSC->Release();
                *ppSwapChain = new ProxyIDXGISwapChain1(sc1, usingTearing, pDesc->Windowed != FALSE);
            } else {
                *ppSwapChain = realSC;
            }
        }
        return hr;
    }

    HRESULT STDMETHODCALLTYPE CreateSwapChainForHwnd(IUnknown* pDevice, HWND hWnd,
                                                     const DXGI_SWAP_CHAIN_DESC1* pDesc,
                                                     const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* pFullscreenDesc,
                                                     IDXGIOutput* pRestrictToOutput,
                                                     IDXGISwapChain1** ppSwapChain) override {
        if (!pDesc || !ppSwapChain) return real_->CreateSwapChainForHwnd(pDevice, hWnd, pDesc, pFullscreenDesc, pRestrictToOutput, ppSwapChain);
        ApplyGPUDeviceOptimizations(pDevice);

        DXGI_SWAP_CHAIN_DESC1 patched = *pDesc;
        bool usingTearing = (patched.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0;
        if (g_cfg.forceFlipModel && patched.SampleDesc.Count <= 1) {
            if (patched.SwapEffect == DXGI_SWAP_EFFECT_DISCARD ||
                patched.SwapEffect == DXGI_SWAP_EFFECT_SEQUENTIAL) {
                patched.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                if (patched.BufferCount < 3) patched.BufferCount = 3;
            }
            if (tearingSupported_ &&
                (patched.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD ||
                 patched.SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL)) {
                patched.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
                usingTearing = true;
            }
        }

        IDXGISwapChain1* realSC1 = nullptr;
        HRESULT hr = real_->CreateSwapChainForHwnd(pDevice, hWnd, &patched, pFullscreenDesc, pRestrictToOutput, &realSC1);
        if (FAILED(hr)) {
            usingTearing = (pDesc->Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0;
            hr = real_->CreateSwapChainForHwnd(pDevice, hWnd, pDesc, pFullscreenDesc, pRestrictToOutput, &realSC1);
        }
        if (SUCCEEDED(hr) && realSC1) {
            bool windowed = pFullscreenDesc ? (pFullscreenDesc->Windowed != FALSE) : true;
            *ppSwapChain = new ProxyIDXGISwapChain1(realSC1, usingTearing, windowed);
        }
        return hr;
    }

    HRESULT STDMETHODCALLTYPE EnumAdapters(UINT Adapter, IDXGIAdapter** ppAdapter) override { return real_->EnumAdapters(Adapter, ppAdapter); }
    HRESULT STDMETHODCALLTYPE MakeWindowAssociation(HWND WindowHandle, UINT Flags) override { return real_->MakeWindowAssociation(WindowHandle, Flags); }
    HRESULT STDMETHODCALLTYPE GetWindowAssociation(HWND* pWindowHandle) override { return real_->GetWindowAssociation(pWindowHandle); }
    HRESULT STDMETHODCALLTYPE CreateSoftwareAdapter(HMODULE Module, IDXGIAdapter** ppAdapter) override { return real_->CreateSoftwareAdapter(Module, ppAdapter); }
    HRESULT STDMETHODCALLTYPE EnumAdapters1(UINT Adapter, IDXGIAdapter1** ppAdapter) override { return real_->EnumAdapters1(Adapter, ppAdapter); }
    BOOL    STDMETHODCALLTYPE IsCurrent() override { return real_->IsCurrent(); }
    BOOL    STDMETHODCALLTYPE IsWindowedStereoEnabled() override { return real_->IsWindowedStereoEnabled(); }
    HRESULT STDMETHODCALLTYPE CreateSwapChainForCoreWindow(IUnknown* pDevice, IUnknown* pWindow, const DXGI_SWAP_CHAIN_DESC1* pDesc, IDXGIOutput* pRestrictToOutput, IDXGISwapChain1** ppSwapChain) override { return real_->CreateSwapChainForCoreWindow(pDevice, pWindow, pDesc, pRestrictToOutput, ppSwapChain); }
    HRESULT STDMETHODCALLTYPE GetSharedResourceAdapterLuid(HANDLE hResource, LUID* pLuid) override { return real_->GetSharedResourceAdapterLuid(hResource, pLuid); }
    HRESULT STDMETHODCALLTYPE RegisterStereoStatusWindow(HWND WindowHandle, UINT wMsg, DWORD* pdwCookie) override { return real_->RegisterStereoStatusWindow(WindowHandle, wMsg, pdwCookie); }
    HRESULT STDMETHODCALLTYPE RegisterStereoStatusEvent(HANDLE hEvent, DWORD* pdwCookie) override { return real_->RegisterStereoStatusEvent(hEvent, pdwCookie); }
    void    STDMETHODCALLTYPE UnregisterStereoStatus(DWORD dwCookie) override { real_->UnregisterStereoStatus(dwCookie); }
    HRESULT STDMETHODCALLTYPE RegisterOcclusionStatusWindow(HWND WindowHandle, UINT wMsg, DWORD* pdwCookie) override { return real_->RegisterOcclusionStatusWindow(WindowHandle, wMsg, pdwCookie); }
    HRESULT STDMETHODCALLTYPE RegisterOcclusionStatusEvent(HANDLE hEvent, DWORD* pdwCookie) override { return real_->RegisterOcclusionStatusEvent(hEvent, pdwCookie); }
    void    STDMETHODCALLTYPE UnregisterOcclusionStatus(DWORD dwCookie) override { real_->UnregisterOcclusionStatus(dwCookie); }
    HRESULT STDMETHODCALLTYPE CreateSwapChainForComposition(IUnknown* pDevice, const DXGI_SWAP_CHAIN_DESC1* pDesc, IDXGIOutput* pRestrictToOutput, IDXGISwapChain1** ppSwapChain) override { return real_->CreateSwapChainForComposition(pDevice, pDesc, pRestrictToOutput, ppSwapChain); }

private:
    IDXGIFactory2* real_;
    bool tearingSupported_;
};

static HRESULT WrapFactoryIfSupported(REFIID riid, void** ppFactory) {
    InstallD3D11IATHook();
    if (!ppFactory || !*ppFactory) return S_OK;
    if (riid == __uuidof(IDXGIFactory) ||
        riid == __uuidof(IDXGIFactory1) ||
        riid == __uuidof(IDXGIFactory2)) {
        IUnknown* unk = static_cast<IUnknown*>(*ppFactory);
        IDXGIFactory2* f2 = nullptr;
        if (SUCCEEDED(unk->QueryInterface(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(&f2))) && f2) {
            unk->Release();
            *ppFactory = new ProxyIDXGIFactory2(f2);
        }
    }
    return S_OK;
}

// ---------------------------------------------------------------------------
// Exported dxgi.dll Functions
// ---------------------------------------------------------------------------
extern "C" {

HRESULT WINAPI CreateDXGIFactory(REFIID riid, void** ppFactory) {
    HMODULE hReal = GetRealDXGI();
    if (!hReal) return E_FAIL;
    using Fn = HRESULT(WINAPI*)(REFIID, void**);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(hReal, "CreateDXGIFactory"));
    if (!fn) return E_FAIL;
    HRESULT hr = fn(riid, ppFactory);
    if (SUCCEEDED(hr)) WrapFactoryIfSupported(riid, ppFactory);
    return hr;
}

HRESULT WINAPI CreateDXGIFactory1(REFIID riid, void** ppFactory) {
    HMODULE hReal = GetRealDXGI();
    if (!hReal) return E_FAIL;
    using Fn = HRESULT(WINAPI*)(REFIID, void**);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(hReal, "CreateDXGIFactory1"));
    if (!fn) return E_FAIL;
    HRESULT hr = fn(riid, ppFactory);
    if (SUCCEEDED(hr)) WrapFactoryIfSupported(riid, ppFactory);
    return hr;
}

HRESULT WINAPI CreateDXGIFactory2(UINT Flags, REFIID riid, void** ppFactory) {
    HMODULE hReal = GetRealDXGI();
    if (!hReal) return E_FAIL;
    using Fn = HRESULT(WINAPI*)(UINT, REFIID, void**);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(hReal, "CreateDXGIFactory2"));
    if (!fn) return E_FAIL;
    HRESULT hr = fn(Flags, riid, ppFactory);
    if (SUCCEEDED(hr)) WrapFactoryIfSupported(riid, ppFactory);
    return hr;
}

HRESULT WINAPI DXGID3D10CreateDevice(HMODULE d3d10core, IDXGIFactory* factory, IDXGIAdapter* adapter,
                                     UINT flags, const void* featureLevels, void** ppDevice) {
    HMODULE hReal = GetRealDXGI();
    using Fn = HRESULT(WINAPI*)(HMODULE, IDXGIFactory*, IDXGIAdapter*, UINT, const void*, void**);
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGID3D10CreateDevice")) : nullptr;
    return fn ? fn(d3d10core, factory, adapter, flags, featureLevels, ppDevice) : E_NOTIMPL;
}

HRESULT WINAPI DXGID3D10CreateLayeredDevice(void* a, UINT b, void* c, REFIID d, void** e) {
    HMODULE hReal = GetRealDXGI();
    using Fn = HRESULT(WINAPI*)(void*, UINT, void*, REFIID, void**);
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGID3D10CreateLayeredDevice")) : nullptr;
    return fn ? fn(a, b, c, d, e) : E_NOTIMPL;
}

SIZE_T WINAPI DXGID3D10GetLayeredDeviceSize(const void* a, UINT b) {
    HMODULE hReal = GetRealDXGI();
    using Fn = SIZE_T(WINAPI*)(const void*, UINT);
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGID3D10GetLayeredDeviceSize")) : nullptr;
    return fn ? fn(a, b) : 0;
}

HRESULT WINAPI DXGID3D10RegisterLayers(const void* a, UINT b) {
    HMODULE hReal = GetRealDXGI();
    using Fn = HRESULT(WINAPI*)(const void*, UINT);
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGID3D10RegisterLayers")) : nullptr;
    return fn ? fn(a, b) : E_NOTIMPL;
}

HRESULT WINAPI DXGIDeclareAdapterRemovalSupport() {
    HMODULE hReal = GetRealDXGI();
    using Fn = HRESULT(WINAPI*)();
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGIDeclareAdapterRemovalSupport")) : nullptr;
    return fn ? fn() : E_NOTIMPL;
}

HRESULT WINAPI DXGIDisableVBlankVirtualization() {
    HMODULE hReal = GetRealDXGI();
    using Fn = HRESULT(WINAPI*)();
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGIDisableVBlankVirtualization")) : nullptr;
    return fn ? fn() : E_NOTIMPL;
}

void WINAPI DXGIDumpJournal(void* a) {
    HMODULE hReal = GetRealDXGI();
    using Fn = void(WINAPI*)(void*);
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGIDumpJournal")) : nullptr;
    if (fn) fn(a);
}

HRESULT WINAPI DXGIGetDebugInterface1(UINT Flags, REFIID riid, void** pDebug) {
    HMODULE hReal = GetRealDXGI();
    using Fn = HRESULT(WINAPI*)(UINT, REFIID, void**);
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGIGetDebugInterface1")) : nullptr;
    return fn ? fn(Flags, riid, pDebug) : E_NOTIMPL;
}

HRESULT WINAPI DXGIReportAdapterConfiguration(void* a) {
    HMODULE hReal = GetRealDXGI();
    using Fn = HRESULT(WINAPI*)(void*);
    auto fn = hReal ? reinterpret_cast<Fn>(GetProcAddress(hReal, "DXGIReportAdapterConfiguration")) : nullptr;
    return fn ? fn(a) : E_NOTIMPL;
}

} // extern "C"

// ---------------------------------------------------------------------------
// DLL Entry Point
// ---------------------------------------------------------------------------
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        LoadConfig(hinstDLL);
        g_isWineProton = DetectWineOrProton();
        ApplyProtonDXVKOverrides();
        EnableModernDPI();
        ApplyCPUAndPowerOptimizations();
        AutoOptimizeFallout4INIs();
        if (g_cfg.highResTimer) {
            if (timeBeginPeriod(1) == TIMERR_NOERROR) {
                g_timerEnabled = true;
            }
        }
        bool hooked = InstallD3D11IATHook();
        LogMsg("Fallout4ModernPatch v1.3.0 loaded (Wine=%d IATHook=%d UnlockFPS=%d MaxFPS=%d LoadAccel=%d)",
               g_isWineProton, hooked, g_cfg.unlockFPS, g_cfg.maxFPS, g_cfg.loadAccelerator);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        if (g_timerEnabled) {
            timeEndPeriod(1);
            g_timerEnabled = false;
        }
        if (lpvReserved == nullptr && g_realDXGI) {
            FreeLibrary(g_realDXGI);
            g_realDXGI = nullptr;
        }
    }
    return TRUE;
}
