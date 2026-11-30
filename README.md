# Fallout 4 Modern Patch (`dxgi.dll`)

> **Languages / Idiomas:** [English](#english) | [Español](#español)

---

## English

**100% self-contained single-file `dxgi.dll` (64-bit `x64`)** performance, Load Accelerator, GPU, CPU, RAM, and bug-fix patch — zero external dependencies and **zero manual `.ini` editing** — for **Fallout 4** on **Windows 10/11 (Desktop & Handhelds: Lenovo Legion Go S / AMD Ryzen Z2 Go, Legion Go, ROG Ally)** and **Steam Deck / SteamOS / Proton**.

### Key Improvements (v1.2.0)

- **Built-In Smart Load Accelerator (3x–5x Faster Loading Screens!):** Detects active `.ba2` asset streaming (`GetProcessIoCounters` > 2.5 MB/s) + fast frames (< 3.5 ms) with **zero D3D11 context hooks** and automatically uncaps FPS during loading screens (500–2000+ FPS), then smoothly resumes the **120 FPS** cap the moment gameplay or menus appear — keeping Havok physics, lockpicking, terminals, dialogue, and handheld battery intact!
- **SteamStub-Safe 60+ FPS Unlock & Modern DXGI Flip Model:** Re-verifies the `D3D11CreateDeviceAndSwapChain` IAT hook after SteamStub unpacks, upgrades to **Triple-Buffered Flip Model (`FLIP_DISCARD`, `BufferCount = 3`) + `ALLOW_TEARING`** (VRR/FreeSync/G-Sync), sets `SetMaximumFrameLatency(1)` & `SetGPUThreadPriority(+5)`, selects high-performance GPU (`DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE`), and eliminates per-frame `Present()` mutexes.
- **CPU & System:** `ABOVE_NORMAL_PRIORITY_CLASS`, 1 ms timer (`timeBeginPeriod(1)`), Windows 11 22H2+ EcoQoS & `IGNORE_TIMER_RESOLUTION` anti-throttling, `Per-Monitor DPI Awareness V2`.
- **100% Binary-Verified `Fallout4.exe` Auto-INI Optimizer (Registry/OneDrive-aware, `.orig.bak` backup, writes `Fallout4Custom.ini` to survive Launcher resets):**
  - Enforces `[NVFlex] bNVFlexEnable=0` (fixes RTX 2000/3000/4000 Weapon Debris CTD), `bForceIgnoreSmoothness=1`, `iPresentInterval=0`, `[HAVOK] fMaxTime=0.0083` (120 FPS).
  - Enables genuine Creation Engine multi-threading (`iNumHWThreads`, `bMultiThreadedAccumulation`, `bMultiThreadedRenderingUNP`, `bDynamicObjectQueryManager`, `bUseThreadedParticleSystem`, `bUseThreadedMorpher`, `bUseThreadedTempEffects`, `bUseMultiThreadedFaceGen`, `bUseMultiThreadedTrees`, `bBackgroundLoadLipFiles`), Precombines/Previs (`bUseCombinedObjects=1`, `bUsePreCulledObjects=1`), Compute-Shader Tiled Lighting (`iTiledLightingMinLights=20`), and Single-Pass Directional Shadows (`bSinglePassDirShadow=1`).
  - **AMD Ryzen Z2 Go (Legion Go S / Radeon 680M) & Steam Deck APU Profile:** Keeps godrays (`iVolumetricLightingQuality=0`) and native SSAO (`bSAOEnable=1`) visible while disabling heavy NVIDIA HBAO+ (`[NVHBAO] bEnable=0`), optimizing local/focus shadow falloff (`flocalShadowMapHalveEveryXUnit=500`, `fMaxFocusShadowMapDistance=300`, `uiShadowFilter=2`), tessellation (`50.0`), grass (`iMinGrassSize=60`), particles (`450`), and unified 16 GB RAM cell buffers (`iPreloadSizeLimit=256 MB`).

### Installation (Single File)
1. Download `dxgi.dll` from [Releases](https://github.com/Gohux/fallout4-fixes/releases) and copy it next to `Fallout4.exe`.
2. **On Steam Deck / SteamOS / Linux (Proton):** copy and paste into Steam Launch Options:
```bash
WINEDLLOVERRIDES="dxgi=n,b" %command%
```

---

## Español

Parche **100% autocontenido en un solo archivo `dxgi.dll` (64-bit `x64`)** con **Acelerador de Cargas integrado** y optimizaciones profundas de **GPU, CPU, RAM y bugs** — sin dependencias externas y **sin editar `.ini` manualmente** — para **Fallout 4** en **Windows 10/11 (PC y Handhelds: Lenovo Legion Go S / AMD Ryzen Z2 Go, Legion Go, ROG Ally)** y **Steam Deck / SteamOS / Proton**.

### Mejoras incluidas (v1.2.0)

- **Acelerador Inteligente de Pantallas de Carga integrado (cargas 3x–5x más rápidas):** Detecta la lectura intensiva de archivos `.ba2` (`GetProcessIoCounters` > 2.5 MB/s) + cuadros rápidos (< 3.5 ms) **sin hooks frágiles en el contexto D3D11** y desbloquea los FPS sin límite durante pantallas de carga (500–2000+ FPS), volviendo automáticamente al tope suave de **120 FPS** en menús y juego para proteger físicas Havok, ganzúas, terminales y la batería de tu *handheld*.
- **Desbloqueo 60+ FPS resistente a SteamStub + Modern DXGI Flip Model:** Re-verifica el *hook* IAT en `D3D11CreateDeviceAndSwapChain` tras SteamStub, activa **Flip Model Triple Buffering (`FLIP_DISCARD`, 3 búferes) + `ALLOW_TEARING`** (VRR/FreeSync/G-Sync), `SetMaximumFrameLatency(1)`, `SetGPUThreadPriority(+5)`, selección de GPU de alto rendimiento y `Present()` sin *mutex*.
- **CPU y sistema:** `ABOVE_NORMAL_PRIORITY_CLASS`, temporizador de 1 ms, anti-throttling de Windows 11 22H2+ (EcoQoS + `IGNORE_TIMER_RESOLUTION`), `Per-Monitor DPI Awareness V2`.
- **Auto-optimizador con claves 100% verificadas en el binario `Fallout4.exe` (soporta OneDrive/Registro, respaldo `.orig.bak` y `Fallout4Custom.ini`):**
  - Fuerza `[NVFlex] bNVFlexEnable=0` (fix de crash CTD en RTX 2000/3000/4000), `bForceIgnoreSmoothness=1`, `iPresentInterval=0`, `[HAVOK] fMaxTime=0.0083` (120 FPS).
  - Activa los subsistemas multihilo reales del motor (`iNumHWThreads`, `bMultiThreadedAccumulation`, `bMultiThreadedRenderingUNP`, `bDynamicObjectQueryManager`, `bUseThreadedParticleSystem`, `bUseThreadedMorpher`, `bUseThreadedTempEffects`, `bUseMultiThreadedFaceGen`, `bUseMultiThreadedTrees`, `bBackgroundLoadLipFiles`), Precombines/Previs (`bUseCombinedObjects=1`, `bUsePreCulledObjects=1`), Iluminación Tiled por Compute Shaders (`iTiledLightingMinLights=20`) y sombras direccionales de una pasada (`bSinglePassDirShadow=1`).
  - **Perfil optimizado para AMD Ryzen Z2 Go (Legion Go S / Radeon 680M) y Steam Deck:** Mantiene *godrays* (`iVolumetricLightingQuality=0`) y SSAO nativo (`bSAOEnable=1`) visibles mientras desactiva el pesado NVIDIA HBAO+ (`[NVHBAO] bEnable=0`), optimiza sombras locales/foco (`flocalShadowMapHalveEveryXUnit=500`, `fMaxFocusShadowMapDistance=300`, `uiShadowFilter=2`), teselación (`50.0`), hierba (`iMinGrassSize=60`), partículas (`450`) y búferes para RAM unificada de 16 GB (`iPreloadSizeLimit=256 MB`).

### Instalación (1 solo archivo)
1. Descarga `dxgi.dll` desde [Releases](https://github.com/Gohux/fallout4-fixes/releases) y cópialo junto a `Fallout4.exe`.
2. **En Steam Deck / SteamOS / Linux (Proton):** copia y pega en las opciones de lanzamiento de Steam:
```bash
WINEDLLOVERRIDES="dxgi=n,b" %command%
```
