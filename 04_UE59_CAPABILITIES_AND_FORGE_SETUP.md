# UE 5.9 + VFXForge v1.3 Setup Guide & Native UE 5.9 / NiagaraFluids Capability Reference

> **Purpose:**  
> 1. Unblocks **UE 5.9 + VFXForge v1.3** setup and sandbox-safe C++ compilation (`-NoUBA`) on any Windows workstation where UE 5.9 is installed (or just freshly installed).  
> 2. Documents the **upgraded `VFXForge v1.3` tools** now checked into `SerenityFlowUE59/Plugins/VFXForge/` and the **native UE 5.9 + stock `NiagaraFluids` capabilities** discovered in the engine source — strictly as an **open engineering toolbox** (zero prescribed formulas; full creative & technical autonomy per `03_VISUAL_REVIEW_AND_3X4_HANDOFF.md`).

---

## 1. One-Command UE 5.9 + VFXForge v1.3 Setup

`SerenityFlowUE59/Plugins/VFXForge` in this repository has now been upgraded in-place to **`VFXForge v1.3` (`EngineVersion: "5.9.0"`, `262` MCP tools)**, and `SerenityFlowUE59/Config/ForgeSandbox.marker` is included so the VFXForge MCP gateway authorizes this project automatically.

### Step 1 — Ensure Unreal Engine 5.9 is installed on the machine
- `SerenityFlowUE59/SerenityFlowUE59.uproject` and its `.uasset`/`.umap` files are saved with **`UE 5.9.0`** (`PackageFileVersion UE 5.9`) and cannot be opened in UE 5.8.
- If **UE 5.8** is currently open on the machine, close that UE 5.8 editor instance first so ports `19090` / `19091` and `.uproject` associations do not collide.
- `Setup_And_Build_UE59.ps1` has been upgraded to auto-detect custom UE 5.9 installs registered under `HKCU:\Software\Epic Games\Unreal Engine\Builds` as well as custom folders (`<Drive>:\*\UE_5.9`). If UE 5.9 is in another custom path, pass `-UE59Root "X:\Path\To\UE_5.9"`.

### Step 2 — Build `VFXForge v1.3` (`-NoUBA`) & Launch UE 5.9 Editor
From the repository root in PowerShell:

```powershell
.\Setup_And_Build_UE59.ps1
# Or explicitly pass a custom engine path:
# .\Setup_And_Build_UE59.ps1 -UE59Root "D:\Path\To\UE_5.9"
```

**Important sandbox note (why UBT `-NoUBA` is now used):**
- Running `RunUAT.bat BuildPlugin` inside a sandboxed AI terminal spawns `UbaServer` (`0.0.0.0:1345`) and can hang indefinitely.
- `Setup_And_Build_UE59.ps1` now invokes `dotnet.exe UnrealBuildTool.dll UnrealEditor Win64 Development -Project="...\SerenityFlowUE59.uproject" -NoUBA -WaitMutex` directly, compiling all `VFXForge v1.3` C++ actions cleanly in ~90 seconds without UBA sockets and launching `UnrealEditor.exe` on `/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25`.
- Once UE 5.9 finishes loading (~20–30s), `VFXForge` MCP listens on **`http://127.0.0.1:19090/mcp`** (or **`http://127.0.0.1:19091/mcp`** if `19090` was occupied — check `netstat -ano | findstr "1909"`).

---

## 2. Engine Audit Findings: What UE 5.9 & VFXForge v1.3 Give You (Open Toolbox)

Direct source & content comparison between **`UE 5.8`** and **`UE 5.9`** revealed two important facts you can leverage freely when rethinking the visual architecture for **`3:4` primary framing**:

### A. `VFXForge v1.3` + Native UE 5.9 Niagara Additions
1. **Programmatic GPU `Simulation Stages` Control (New in UE 5.9 + VFXForge v1.3):**
   - In UE 5.8, Python/reflection could not add, reorder, or edit GPU `Simulation Stages` because stages live inside versioned emitter data — forcing prior scripts to cram ad-hoc math into `Particle Spawn / Particle Update` across two separate emitters.
   - **UE 5.9** introduces `unreal.NiagaraEditApiSimulationStages` (`get_simulation_stages`, `add_simulation_stage`, `remove_simulation_stage`, `move_simulation_stage` — `Source/NiagaraEditor/Private/EditApi/NiagaraEditApiSimulationStages.h`) and exposes `PythonType` on `UNiagaraSimulationStageBase`, `UNiagaraStatelessEmitter`, and `UNiagaraRendererProperties`.
   - **`VFXForge v1.3`** also natively exposes:
     - `Niagara.inspect_simulation_stage_stack` & `Niagara.edit_simulation_stage_stack`
     - `Niagara.add_stateless_emitter`
     - `Niagara.apply_stack_issue_fix`
2. **Octagon / Custom Sprite Cutout Mode (`ENiagaraSpriteCutoutMode::Custom` in UE 5.9):**
   - UE 5.9 replaces `bUseMaterialCutoutTexture` on `UNiagaraSpriteRendererProperties` with `CutoutMode` (`None`, `Custom`, `Material`, `Texture`) and built-in octagon geometry (`GetDefaultCutoutOctagon`), trimming corner pixel overdraw on circular masked/dithered grain sprites at high particle counts.
3. **Crash-Safe Native Asset Operations (`UE::Niagara::AssetOperations`):**
   - UE 5.9 repairs overview graph nodes and emitter handle invalidations cleanly during scripted emitter/renderer edits (`NiagaraSystemAssetOperations.h`, `NiagaraRendererAssetOperations.h`).
4. *(Note on Portability)*: Remember from `02_PROJECT_RESET_SITUATION_AND_GOALS.md` Goal 5 that the final deliverable system must run on **stock `Niagara` + `NiagaraFluids`** at `>= 60 FPS` (avoid depending on experimental runtime plugins like `NiagaraNanite` for the release asset unless testing lookdev ideas). Because `Plugins/FX/NiagaraFluids` content & shaders are identical between UE 5.8 and UE 5.9, any stock `Niagara` + `NiagaraFluids` architecture built in UE 5.9 remains clean and portable.

### B. Underused Stock `NiagaraFluids` Building Blocks Already Shipped in the Engine
Previous iterations (`P1` through `P26v3`) relied heavily on hand-scripted analytical wave formulas in Scratch Pad HLSL, which contributed to the **stiff, mechanical look** and **flat/unclear front-view wave & color read** noted in `03_VISUAL_REVIEW_AND_3X4_HANDOFF.md`. When designing your own solution, note that `Engine/Plugins/FX/NiagaraFluids/Content/` already ships native GPU building blocks such as:

- **3D Voxel Volumetric Self-Shadowing / AO & Macro Normals (`Modules/Grid3D/`):**
  - `Grid3D_BakeAmbientOcclusion.uasset`
  - `Grid3D_BakeAmbientOcclusionAndNormals.uasset`
  - `Grid3D_BakeDirectionalLight.uasset` / `Grid3D_BakePointLight.uasset`
  *(Useful when millions of tiny grain sprites lose deep crevice pockets or read flat/velvety under standard shadow maps from a Straight-On camera).*
- **3D Grid Velocity Evolution, Curl & Vorticity Confinement (`Modules/Grid3D/`):**
  - `Grid3D_MaccormackAdvectVector.uasset` / `Grid3D_MaccormackAdvectScalar.uasset`
  - `Grid3D_VorticityConfinementForce.uasset`, `Grid3D_Turbulence.uasset`, `Grid3D_ComputeCurlAtPosition.uasset`, `Grid3D_Advect_Particle.uasset`
- **Granular Sand & PBD Inter-Particle Spacing (`Templates/Sand/` & `Modules/Particles/`):**
  - `Templates/Sand/Systems/SandSystem.uasset` (`SandEmitter.uasset`)
  - `Modules/Particles/PBD_SolveCollisionConstraints.uasset`, `AddParticleToNeighborQuery.uasset`, `Grid3D_FLIP_Coupled.uasset`

> **Reminder on Autonomy:** You are **not** required to use any specific item from the list above — use whatever combination of stock UE 5.9 `Niagara` / `NiagaraFluids`, GPU Simulation Stages, lighting, shading, and simulation design produces an **unmistakably organic, deeply sculpted, clearly colored, non-mechanical `3:4` visual result** when compared directly side-by-side against `References/`.
