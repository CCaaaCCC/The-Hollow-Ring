# CODEBUDDY.md

This file provides guidance to CodeBuddy Code when working with code in this repository.

## What this repository is

Windows-only DirectX 12 sample code in the style of Frank Luna's *Introduction to 3D Game Programming with DirectX 12*. `Common/` is a shared engine/helper layer used by every demo; `Demos/` holds per-chapter executables (currently only `Demos/C8_LitShapes`, the survival game described below); `Shaders/` holds HLSL shared across demos; `External/` vendors DirectXTK12, Dear ImGui, and the DXC compiler; `bin/` is the runtime working directory. There are no tests, no lint step, and no CI.

## Build

Primary entry point:

```
./build_C8.bat
```

It hard-codes the VS install at the top (`C:\Program Files\Microsoft Visual Studio\18\Community`), runs MSBuild on `Demos/C8_LitShapes/LitShapes.sln` as Debug|x64, then copies runtime assets into `bin/` (all `Shaders/*.hlsl` + `*.h`, `Models/skull.txt`, `Models/player/*.txt`, `Models/player_skinned/*.txt`, `dxcompiler.dll`/`dxil.dll`, `D3D12Core.dll`/`d3d12SDKLayers.dll`). Edit the `VS` variable if MSBuild is elsewhere.

Equivalent manual build:

```
"C:/Program Files/Microsoft Visual Studio/18/Community/MSBuild/Current/Bin/MSBuild.exe" \
  Demos/C8_LitShapes/LitShapes.sln -p:Configuration=Debug -p:Platform=x64 -m -v:m -nologo
```

Toolset: every `.vcxproj` currently uses `v145` (VS 2026). To move the tree to another machine, `fix_toolset.ps1` rewrites `PlatformToolset` in all non-package projects and also copies the DXC DLLs to `bin/`:

```
powershell -ExecutionPolicy Bypass -File fix_toolset.ps1 -Toolset v143   # VS 2022
```

Output: `bin/LitShapes_debug64.exe` (or `_release64`). **Always run from inside `bin/`** — all asset paths are relative (`Shaders\...`, `Models/skull.txt`, `Textures/...`) and `d3dApp.cpp` exports `D3D12SDKPath = ".\\D3D12\\"` for the Agility SDK. Debug builds also require `d3d12SDKLayers.dll` in `bin/D3D12/` next to `D3D12Core.dll` (the build script copies it).

HLSL is compiled at runtime with DXC (`d3dUtil::CompileShader`), not at build time. Any shader referenced by the running app must exist under `bin/Shaders`. The vcxproj only stages `SharedTypes.h`, `Common.hlsl`, `LightingUtil.hlsl`, `BasicColor.hlsl`, `BasicLit.hlsl`, `GameFX.hlsl` via `CopyFileToFolders`; the batch script stages everything. Adding a new shader means adding it to `Shaders/` and either using `build_C8.bat` or adding a `CopyFileToFolders` entry.

## Architecture

### Layering

- `Common/` — reusable app framework and utilities, compiled directly into each demo's vcxproj (no static library).
- `Demos/<Name>/` — one executable per chapter: `<Name>App.cpp/.h` subclassing `D3DApp`, plus a `FrameResource` describing per-frame GPU resources.
- `Shaders/` — HLSL plus `SharedTypes.h`, the single source of truth for C++/HLSL shared struct layouts.
- `External/` — vendored source; do not modify.

### Application framework

`D3DApp` (`Common/d3dApp.h`) owns the window, DXGI factory/adapter, `ID3D12Device5`, direct command queue/allocator/list, fence, two swap-chain buffers, RTV/DSV descriptor heaps, `DirectX::GraphicsMemory` (per-draw linear allocator), `ResourceUploadBatch`, and ImGui. `Run()` pumps messages and calls `Update`/`Draw`; a derived app overrides `Initialize`, `OnResize`, `Update`, `Draw`, `UpdateImgui`, and mouse handlers. `D3DApp::UpdateImgui` starts the ImGui frame, so overrides must call the base first.

Typical `Initialize` order in a demo (`Demos/C8_LitShapes/LitShapesApp.cpp:106`):

1. `D3DApp::Initialize()`
2. `mUploadBatch->Begin(DIRECT)`, build geometry, `End(...)` returns a `std::future`
3. root signature → `CbvSrvUavHeap::Init` → `InitImgui` → shaders/input layout → materials → scene → frame resources → PSOs
4. `result.wait()` before first use

### Frame resources and per-object constants

`gNumFrameResources` (3 in LitShapes) is declared `extern` in `Common/d3dUtil.h` and must be defined once in the demo `.cpp`. Each `FrameResource` has its own command allocator, upload buffers (`UploadBuffer<PerPassCB>`, `MaterialData`, `InstanceData`), and fence value. `Update` rotates through them and waits on the current one's fence before writing.

Per-object constants are not in `FrameResource`. They are allocated every frame from `GraphicsMemory` and the `GraphicsResource` handle is stored in the `RenderItem`; it must stay alive until `mLinearAllocator->Commit(...)` in `Draw` (`LitShapesApp.cpp:383`, `:270`).

### Bindless descriptors

`CbvSrvUavHeap` (`Common/DescriptorUtil.h`) is a singleton descriptor heap (16384 slots) that hands out/recycles free indices. CPU-side `Texture`/`Material` store `*BindlessIndex`; those indices travel to the GPU inside `MaterialData`/`PerObjectCB`, and shaders do `ResourceDescriptorHeap[idx]`. `SamplerHeap` fills a fixed table indexed by the `SAM_*` defines in `Shaders/SharedTypes.h`, read in HLSL as `SamplerDescriptorHeap[SAM_...]`.

### Shared C++/HLSL types

`Shaders/SharedTypes.h` defines every cbuffer/struct once using `DEFINE_CBUFFER` macros: HLSL sets `HLSL_CODE` (via `Common.hlsl`) and gets `cbuffer`; C++ includes it directly and gets `struct`. Register bindings (`b0`/`b1`, `t0`/`t1`) must match the root signature built in the demo. In LitShapes the mapping is named by `GFX_ROOT_ARG_*` in `FrameResource.h:12` and consumed in `LitShapesApp::BuildRootSignature` — keep the enum order and the `CD3DX12_ROOT_PARAMETER` order in sync. Changing a struct's field order or alignment breaks both sides.

### Shader compilation

`d3dUtil::CompileShader(filename, args)` loads the HLSL from disk (relative path), runs DXC with `utils->LoadFile`, and returns DXIL. Entry points are conventionally `VS`/`PS`/`HS`/`DS`/`MS` or custom names, profiles `*_6_6`, with variants selected by `-D` defines (`DRAW_INSTANCED`, `SKINNED`, `ALPHA_TEST`, `IS_SHADOW_PASS`). Debug builds add `-Zi -Od` and write PDBs under `HLSL PDB/` in the working directory.

`ShaderLib`, `PsoLib`, `MaterialLib`, `TextureLib` are optional singletons that pre-create the full book catalog of shaders/PSOs/materials/textures for demos that share it. `C8_LitShapes` does **not** use them: it compiles only `BasicLit.hlsl` and `GameFX.hlsl` and builds its own PSOs/materials. `MaterialLib` expects `Textures/...` files that are not currently in the repo, so don't call it from a new demo unless those assets are added.

### Geometry and models

- `MeshGen` procedurally builds box/grid/sphere/cylinder/quad; `d3dUtil::BuildShapeGeometry` concatenates them into one VB/IB with `MeshGeometry::DrawArgs` keys `"box"`, `"grid"`, `"sphere"`, `"cylinder"`, `"quad"`.
- `d3dUtil::BuildSkullGeometry` parses `Models/skull.txt`.
- `LoadM3d` + `SkinnedData` load the binary `.m3d` format (skinned models, animation clips).
- `Common/MeshUtil.h` defines `MeshGeometry`/`SubmeshGeometry` (CPU copies plus GPU buffers and per-submesh draw ranges).

### Current demo: The Hollow Ring

`Demos/C8_LitShapes` is a small action-survival game built on the framework above: a start menu picks one of three difficulty presets (RELAXED / STANDARD / NIGHTMARE), WASD movement, mouse-orbit third-person camera, 3 HP, 3–6 floating skulls that charge and fire fireballs, plus 0–3 risen zombies that claw out of the ground and chase the player. Shift triggers a soul-fire dash with brief i-frames. The arena is a ritual ring inside an open 65 m graveyard under a 120 s day/night cycle. The knight fights back: LMB/J performs a 110-degree melee fan and RMB/K fires a camera-aimed soul bolt; enemies have health, can be killed and respawn after a reinforcement delay. Each run scatters 4–6 ritual pylons; approaching one triggers a guard wave and destroying all of them completes the run (`RunState::Victory`). A run ends on the third hit or on victory; score is survival seconds × 10 plus kill/pylon/victory bonuses, and each preset keeps its own best score and best clear time in `best_score.txt` in the working directory (`bin/`).

- `SurvivalGame.h/.cpp` is the CPU-only simulation: run state, chosen `DifficultyPreset` (which stretches/compresses the tier timeline and scales windup, cooldown, fire interval, fireball speed, aim lead, zombie count/speed, pylon count/HP, guard-wave size and reinforcement delay in `DifficultyAt()`), player/enemy/zombie/fireball/bolt/pylon state, dash, formation movement, the global attack director, continuous projectile collision, static circle colliders, melee fan combat, enemy health/kills/reinforcement, pylon guard waves/destruction/victory, invulnerability and scoring. It also owns the day/night clock (`mDayTime`, `GetDaylightFactor()`) and the daytime attack slowdown (`EffectiveWindupTime()`, cooldown/interval multipliers in `FireEnemyProjectile()`) plus the daytime zombie speed penalty in `UpdateZombies()`. It has no D3D12/ImGui/audio dependency. `SetStaticColliders()` / `SetPylonSpots()` are called once from `LitShapesApp::Initialize()`; movement, enemy spawns and projectiles all use the same 65 m `WorldRadius` and circle push-out (`ResolveStaticColliders()`).
- `LitShapesApp` owns rendering. It keeps fixed pools of `RenderItem`s for the player, the soul flame, fireball cores/halos, player bolt cores/halos, trails, charge orbs, ground telegraphs, the risen, the six pylon actors (model colour groups + crystal glow + HP ring + scorch mark) and the single `FX_SLASH` arc, and only toggles visibility/world matrices per frame. `SyncGameToRenderItems()` resolves `mDaylight` and `mToSun` once per frame; `UpdateMainPassCB()` interpolates ambient light, directional light, fog and the clear colour from them, with a small dawn shift per destroyed pylon. `UpdatePylonVisuals()`, `UpdateBoltVisuals()` and `UpdateSlashVisual()` drive the new combat visuals.
- The player avatar is a colour-grouped knight generated by `tools/blender_assets.py` and converted by `tools/glb_to_model.py` into `Models/player_skinned/` (skinned parts + `player_rig.txt` with Idle/Walk/Run/Attack/Cast/Hit clips). `LitShapesApp` loads it with `d3dUtil::BuildSkinnedTxtModelGeometrySet()`; missing assets fall back to the legacy static `Models/player/` knight and then to the procedural ghost built in `BuildPlayerGhost()`. Skinned parts render in `RenderLayer::Skinned` with the `skinned` PSO; `BasicLit.hlsl` applies `ApplySkinning()` under `SKINNED=1` and reads the 96-matrix palette from the b2 `SkinnedCB` root parameter. `UpdateSkinnedPlayerVisuals()` blends Idle/Walk/Run by speed and plays one-shot Attack/Cast/Hit reactions triggered by `MeleeSwung`/`BoltFired`/`PlayerHit`; dashing skips the red hit-blink so i-frames read as a soul dash.
- Zombies and all props remain static colour-grouped meshes. The zombie avatar is loaded from `Models/zombie/manifest.txt` by `d3dUtil::BuildTxtModelGeometrySet()`; missing files fall back to primitive box/sphere parts.
- The risen (`SurvivalGame::Zombie`) spawn 16–19 m out, rise for 1.6 s, then shamble at `Difficulty::ZombieSpeed` (×0.72 in daylight) with a lateral weave. Contact inside 1.25 m calls `ApplyPlayerHit()`, then knocks the zombie back into a 2 s stagger with a 2.4 s attack cooldown. They push each other and the skulls but never the player. They have 2 HP and can be killed by the melee fan or a soul bolt; `ZombieKilled` starts a 1 s sink-and-darken animation on the actor, and `mReinforceTimer` delays reactivation. `UpdateZombieVisuals()` drives the rise-out-of-ground offset, walk bob, smoothed yaw, hit-flash eyes and death sink.
- Graveyard props (headstones, Celtic crosses, dead trees, crypts, iron fences, obelisks, stone lanterns, ritual pillars, ritual pylons) are Blender-authored models staged under `Models/props/<name>/`. `AddModelInstance()` creates one `RenderItem` per colour group sharing a world matrix; missing models fall back to the old primitives (headstones/trees) or are skipped. `BuildArena()` swaps the 16 old cylinders for `pillar`/`pillar_broken` and registers their colliders. `BuildGraveyard()` registers per-type circle colliders (`tree 0.55`, `crypt 3.4`, `obelisk 0.85`, `pillar 0.95`, `cross 0.5`, `fence 1.5`, `lantern 0.45`, `headstone 0.45`) and `BuildPylons()` builds the six objective actors separately so each can be hidden/scorched.
- Combat is entirely in the simulation: `TryMelee()` tests a ±55° fan at 2.35 m against skulls, zombies and pylons and applies knockback; `TryFireBolt()` uses a 4-slot bolt pool aimed by camera yaw, and `UpdateBolts()` sweeps each bolt against enemies, living pylons, static colliders and the world edge. Pylons only take melee damage. Kills increment `mKillCount`/`mBonusScore`, start `mReinforceTimer`, and later find a free fixed-pool slot instead of only growing the high-water counts. `UpdatePylons()` handles the one-shot 11 m guard wave, destruction, 500-point reward and the all-pylons-destroyed victory (+1000).
- `LitShapesApp::GeneratePylonSpots()` rejection-samples six pylon spots with a fixed seed (radius 32–58 m, ≥20 m apart, ≥4 m from colliders), then `ResetRun()` activates the first N for the chosen preset. `UpdatePylonVisuals()` keeps model parts, `FX_EYE` crystal, `FX_TELEGRAPH` HP ring (progress = remaining HP ratio) and the scorch quad in sync with `SurvivalGame::Pylon`.
- `RenderLayer::Sky` draws first and holds a 220 m sphere whose `FX_SKY` shader branch renders the gradient, sun/moon discs and stars. Sky parameters travel as `gMiscFloat4 = (sunDir.xyz, daylight)`, so no new cbuffer fields were added.
- Dynamic enemies and decorative skulls share one `mSkullInstances` buffer and one instanced draw; `InstanceData::Alpha` fades them to 0.35 in daylight. `InstanceData` is 144 bytes (two matrices, two uints, alpha + pad) and must stay in sync with the HLSL struct.
- `BuildGraveyard()` scatters props with a fixed seed and rejection sampling across the 24–68 m graveyard outside the 22 m ritual ring (crypts first with a 7 m berth, then trees, headstones, crosses, fences, obelisks, lanterns, mounds, hills and decor skulls). Every placed prop that can act as cover registers a circle collider for movement/projectiles; the 16 ring pillars use r = 0.95 m.
- `Shaders/GameFX.hlsl` renders all unlit/additive effects (fireball, halo, trail, charge, telegraph, eyes, ghost rim, sky, and the `FX_SLASH` ground arc). Effect type/intensity/seed/progress travel in `PerObjectCB::gMiscUint4/gMiscFloat4`, so the root signature and `SharedTypes.h` layout stay unchanged. `fx_opaque`, `fx_additive` and `fx_sky` PSOs are built in `BuildPSOs`; `opaque_instanced` uses alpha blending. The shared `quad` submesh is centred on the origin so `FX_TELEGRAPH` / `FX_SLASH` / sigil / scorch quads rotate around their world position.
- `Shaders/BasicLit.hlsl` adds distance fog from the existing `PerPassCB` fog fields, a procedural tile pattern on the ritual floor (`gMiscUint4.x == 10`), graveyard soil (`== 11`) and per-instance alpha (`DRAW_INSTANCED`).
- Feedback: `UpdateFollowCamera()` adds a decaying three-frequency shake (hit / nearby burst / pylon break) and rebuilds the projection with a dash FOV kick; `EmitBurst()` puts explosion sparks through the shared trail pool with a caller-supplied material; dash shedding and soul-bolt wakes use the same pool with the cyan `soulTrail` material. The minimap is drawn on the ImGui foreground draw list (62 px radius, absolute world XZ), and `UiLayoutScale()` compensates for DPI-virtualized client rects so it stays at the visual top-right.
- `ProceduralAudio.h/.cpp` synthesizes all PCM at startup and plays it through XAudio2 (`xaudio2.lib`); there are no WAV assets. It degrades to silence if no audio device is available. Sounds include ambient drone, charge, fireball, hit, death, dash, zombie groan (panned by `GetZombiePan`), swing whoosh, melee impact, soul-bolt fire, skull/zombie deaths, pylon hit/break and an ascending victory arpeggio.
- Keyboard/mouse hotkeys (Space/R/P/Shift/M, LMB/J melee, RMB/K soul bolt) are edge-detected with `GetAsyncKeyState` in `PollHotkeys`/`Update`, not `WM_KEYDOWN`, so they stay reliable with a Chinese IME active. In the Ready state, `A`/`D` and `←`/`→` cycle the difficulty preset (clicking the menu rows also works); `M` returns to the menu from Paused/GameOver/Victory via `ReturnToMenu()`. Esc pause handling is in `MsgProc`, and Esc key-up is consumed to prevent the base app's quit behavior. WASD uses `d3dUtil::IsKeyDown`; mouse look uses cursor capture/recentering. The same left click that starts/continues a run is suppressed from firing a melee swing on that frame.
- `best_score.txt` now stores six ints: `score0 time0 score1 time1 score2 time2`, where time is the best clear time in tenths of a second (0 = not cleared). A legacy three-score file migrates the scores and leaves times at 0; a legacy single-value file becomes the STANDARD record. `CurrentBestScore()` / `CurrentBestTime()` return the active preset's records for the HUD/menu; `CommitVictoryRecord()` updates both when a run is completed.
- The demo has no texture assets. All visuals come from lit vertex-colour-free materials, procedural shader effects, additive blending, fog, dynamic point lights and the procedural sky.
- `tools/blender_assets.py` builds every prop (including `ritual_pylon`), the knight and the zombie procedurally in headless Blender, exports GLB and renders Workbench previews to `.screenshots/`. The knight gets a 21-bone armature with rigid vertex groups plus Idle/Walk/Run/Attack/Cast/Hit actions pushed to NLA tracks. `tools/glb_to_model.py` converts a GLB into the text mesh format, mirrors X for the left-handed pipeline, faces +Z, optionally normalises height (`--height`, 0 keeps authored metres) and writes one file per material colour group plus `manifest.txt` (`--prefix`). Skinned GLBs additionally emit per-vertex `SkinCount: 4` weight/joint data and `<prefix>_rig.txt` (bone parents, inverse bind matrices, clips). The ritual pylon is 3.6 m tall with `stone`, `stoneLight`, `rune` and `crystal` colour groups; `LitShapesApp::BuildPylons()` falls back to a primitive stone base/shaft plus a crystal box if the model is missing.

### Conventions

- Matrix data is stored row-major and multiplied `mul(vector, matrix)` in HLSL, so C++ transposes every matrix before writing it to a cbuffer (`XMStoreFloat4x4(&out, XMMatrixTranspose(m))`).
- `ComPtr` for COM ownership, `ThrowIfFailed` for HRESULTs, `d3dSetDebugName` for GPU object names.
- Asset/working-directory assumptions are hard-coded; keep new file loads relative to `bin/`.
- The app requires `D3D_FEATURE_LEVEL_12_2`; WARP fallback is commented out in `d3dApp.cpp`.

### Adding a demo

Copy `Demos/C8_LitShapes`, rename the project/GUID/target, keep all `Common/*.cpp` and the DirectXTK12/ImGui sources in the vcxproj, keep `<OutDir>..\..\bin\</OutDir>` and the `stdcpp17` setting, define `gNumFrameResources` in the new app `.cpp`, and stage any new HLSL to `bin/Shaders`. Debug builds auto-enable the D3D12 debug layer and DXGI debug factory, which is why the SDK layer DLL must be present at runtime.
