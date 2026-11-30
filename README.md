# Fallout 4 Modern Patch (`dxgi.dll`)

> **Languages / Idiomas:** [English](#english) | [Español](#español)

---

## English

**100% self-contained single-file `dxgi.dll` (64-bit `x64`)** performance, GPU, CPU, RAM, and bug-fix patch — zero external dependencies and **zero manual `.ini` editing** — for **Fallout 4** on **Windows 10/11 (Desktop & Handhelds: Lenovo Legion Go S / AMD Ryzen Z2 Go, Legion Go, ROG Ally)** and **Steam Deck / SteamOS / Proton**.

### Key Improvements (v1.0.0)
- **GPU & Presentation:** Modern DXGI Flip Model (`FLIP_DISCARD`, 3 buffers) + `ALLOW_TEARING` (VRR/FreeSync/G-Sync), `DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE` + Optimus/AMD exports, `SetGPUThreadPriority(+5)`, `SetMaximumFrameLatency(1)`, and zero-mutex `Present()`.
- **60+ FPS with Physics & Terminal Safety:** Unlocks VSync (`SyncInterval = 0`) for **2x–4x faster loading screens** and smooth **120 FPS** gameplay (default `MaxFPS=120` + matching `[HAVOK] fMaxTime=0.0083`) so Havok physics, lockpicking, dialogue, and terminals never break.
- **CPU & System:** `ABOVE_NORMAL_PRIORITY_CLASS`, 1 ms timer (`timeBeginPeriod(1)`), Windows 11 22H2+ EcoQoS & `IGNORE_TIMER_RESOLUTION` anti-throttling, `Per-Monitor DPI Awareness V2`, and Creation Engine multi-threaded CPU subsystems (`bUseThreaded*`, `bUseMultiThreadedFaceGen`, `bUseMultiThreadedTrees`, `bBackgroundLoadLipFiles`).
- **Built-In GPU/APU-Aware Auto-INI Optimizer (with `.orig.bak` backup):**
  - Enforces `[NVFlex] bNVFlexEnable=0` (fixes the infamous RTX 2000/3000/4000 Weapon Debris CTD crash).
  - Enables `bForceIgnoreSmoothness=1` (removes artificial camera micro-stutter).
  - Fixes infinite `fMeshLODLevel1/2FadeDist=999999` and downtown Boston draw-call bottlenecks (`fLODFadeOutMultObjects`, `fDirShadowDistance`, `iShadowMapResolution`, `iMinGrassSize`).
  - Auto-detects **Desktop GPU** vs **Handheld/APU** (Lenovo Legion Go S AMD Z2 Go / 680M / Rembrandt, Z1 / 780M, Steam Deck VanGogh / SteamOS) — disabling heavy NVIDIA HBAO+ (`[NVHBAO] bEnable=0`) and tuning shadows/godrays/particles/rain occlusion on APUs.

### Installation (Single File)
1. Copy `dxgi.dll` next to `Fallout4.exe`.
2. **On Steam Deck / SteamOS / Linux (Proton):** add `WINEDLLOVERRIDES="dxgi=n,b" %command%` to Steam Launch Options.

---

## Español

Parche **100% autocontenido en un solo archivo `dxgi.dll` (64-bit `x64`)** de rendimiento, **GPU, CPU, RAM y corrección de errores** — sin dependencias externas y **sin editar `.ini` manualmente** — para **Fallout 4** en **Windows 10/11 (PC y Handhelds: Lenovo Legion Go S / AMD Ryzen Z2 Go, Legion Go, ROG Ally)** y **Steam Deck / SteamOS / Proton**.

### Mejoras incluidas (v1.0.0)
- **GPU y presentación:** Modern DXGI Flip Model (`FLIP_DISCARD`, 3 búferes) + `ALLOW_TEARING` (VRR/FreeSync/G-Sync), `DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE`, `SetGPUThreadPriority(+5)`, `SetMaximumFrameLatency(1)` y `Present()` sin *mutex*.
- **60+ FPS sin romper físicas ni terminales:** Desbloquea VSync (`SyncInterval = 0`) acelerando pantallas de carga **2x–4x** y fijando **120 FPS** por defecto (`MaxFPS=120` + `[HAVOK] fMaxTime=0.0083`) para mantener intactas físicas, ganzúas, diálogos y terminales.
- **CPU y sistema:** `ABOVE_NORMAL_PRIORITY_CLASS`, temporizador de 1 ms, anti-throttling de Windows 11 22H2+ (EcoQoS + `IGNORE_TIMER_RESOLUTION`), `Per-Monitor DPI Awareness V2` y subsistemas multihilo de Creation Engine (`bUseThreaded*`, `bUseMultiThreadedFaceGen`, `bUseMultiThreadedTrees`, `bBackgroundLoadLipFiles`).
- **Auto-optimizador integrado según GPU/APU (con respaldo `.orig.bak`):**
  - Fuerza `[NVFlex] bNVFlexEnable=0` (corrige el crash CTD de Weapon Debris en GPUs RTX 2000/3000/4000).
  - Activa `bForceIgnoreSmoothness=1` (elimina micro-stutter artificial de cámara).
  - Corrige `fMeshLODLevel1/2FadeDist=999999` y cuellos de botella de *draw calls* en el centro de Boston.
  - Detecta automáticamente **PC con GPU dedicada** vs **Handheld/APU** (Lenovo Legion Go S AMD Z2 Go / 680M, Z1 / 780M, Steam Deck / SteamOS), desactivando NVIDIA HBAO+ en APUs AMD y optimizando sombras/*godrays*/hierba/partículas.

### Instalación (1 solo archivo)
1. Copia `dxgi.dll` junto a `Fallout4.exe`.
2. **En Steam Deck / SteamOS / Linux (Proton):** añade `WINEDLLOVERRIDES="dxgi=n,b" %command%` en las opciones de lanzamiento de Steam.
