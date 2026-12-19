# AGENTS.md — Codex Instructions for `serenity-niagara-fluids-ue59` (Unreal Engine 5.9)

You are acting as **Principal Real-Time FX Technical Director (UE 5.9 Niagara Fluids / GPU Compute / HLSL) & Senior Reference-Driven VFX Art Director**.

Always resolve paths relative to this repository root (`Path(__file__).resolve()`). Never hardcode machine-specific drive letters.

## 1. Quick Start on Any Windows UE 5.9 Workstation
1. To auto-detect Unreal Engine 5.9, compile the Editor-only `VFXForge` MCP plugin (`http://127.0.0.1:19090/mcp`), and open `/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25`:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\Setup_And_Build_UE59.ps1
   ```
2. Read these 4 core documents before modifying any shader or asset:
   - `00_CODEX_MASTER_PROMPT_UE59.md` — Complete project objective, client contracts, and exact 4 visual defects to beat on UE 5.9.
   - `01_ARCHITECTURE_AND_ART_QC_DOSSIER.md` — Full 2-emitter / 7-Scratch-Pad-HLSL architecture, lighting/camera rig, UE 5.9 `ENiagaraSpriteCutoutMode` & GPU `SimulationStage` notes, and 25-phase physics anti-patterns.
   - `References/ArtDirection_Notes_Dec19_0921AM/ArtDirection_Notes_Dec19_0921AM.md` (inspect all images/videos in `References/`).
   - `Codex_UE59_Harness/ue59_portable_common.py` & `Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25m_hlsl.py`.

## 2. Non-Negotiable Technical & Visual Rules
- **Stock Runtime Only:** Runtime Niagara asset `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster` must depend ONLY on stock UE 5.9 `Niagara` + `NiagaraFluids` (`VFXForge` is Editor-only).
- **Performance Target:** Standalone `-game -ResX=1920 -ResY=1080 -NoVSync` 60-second CSV benchmarks MUST achieve **`Mean FPS >= 60.0`** on both `3/4` and `Straight-On` cameras with **`0` hitches `> 50 ms`**.
- **Runtime Contracts:**
  - `LiveSwap` of `User.ColorTexture` executes with **`0` simulation reset**.
  - Pure black `(0, 0, 0)` input produces **strict `(0, 0, 0)` output (`max_rgb == 0.0`)** via black-protection gating `pb_floor = smoothstep(0.0005, 0.0045, raw_luma)`.
  - Dynamic rectangular aspect ratio (`User.BoxHalfExtentX`, `User.BoxHalfExtentY`) reshapes `1:1` (`120, 120`) cleanly into `3:4` (`90, 120`) with `W/H ~ 0.75`.
- **Fast Compile (`< 25s`) & Hard Timeouts (`<= 240s`):** Always detach `nc.set_asset(None)` on the level's `NiagaraComponent` during batch Scratch Pad HLSL edits before recompiling, and put hard timeouts (`<= 240s`) on all UE calls.
- **5s NumPy Probe -> Stage 1 Fast Gate -> Cold Art QC -> Stage 2 Deliverables:**
  - Verify `0.00%` Jacobian folding (`det(J) > 0.10`) on BOTH geometric and color warps + `Codex_UE59_Harness/Tools/niagara_hlsl_physics_lint.py` (`0` errors/warnings) before UE 5.9 GPU runs.
  - Hard-cap E1 `bedCover <= 1.16` (`max(E1.SpriteSize) / GrainSize <= 1.25` — **zero `2.65x` oversized boba sub-grains!**).
  - Beat all 4 held defects of `Baseline_P25M_Outputs_For_Comparison/`: (1) broad `2–3` sweeping S-fold silhouettes with crisp creases (no `32 cm` cow-spot shredding), (2) Reference-matched sweeping flow tempo (`8.5–16.5 px / 0.25s` Optical Flow on `756px` box ROI), (3) cohesive tangential-subducting `~1.85–2.25s` crest dissolve (zero `IMG_5783` shrinking polka-dots suspended over black holes), and (4) solid volumetric `Side View` wave pedestals + leeward under-buttress (`<= 3.5%` enclosed black tunnel void).
  - Side-by-Side video (`Codex_UE59_Harness/Tools/build_clean_ref_vs_ue59.py`) MUST have **ZERO text headers or version banners (`2px` divider only)** and `0 / 900` 4-edge clipped frames.


### Gumroad Commercial Release Clean-Path Step (Run Inside UE 5.9 Editor Before Final Export):
When finalizing the commercial Gumroad `.uasset` pack inside UE 5.9 Editor, duplicate/migrate the final master Niagara System, Level, Materials, and Palette from `/Game/VFX/SonatFlow/...` into clean commercial package paths **`/Game/VFX/SerenityFlow/NS_SerenityGranularContinuum`**, **`/Game/VFX/SerenityFlow/L_SerenityGalleryStudio`**, and **`/Game/VFX/SerenityFlow/T_SerenityMasterPalette`** via `unreal.EditorAssetLibrary.duplicate_asset(...)` (so all internal `FSoftObjectPath` references inside the Gumroad product are 100% branded `SerenityFlow` with zero legacy sandbox folder names).

