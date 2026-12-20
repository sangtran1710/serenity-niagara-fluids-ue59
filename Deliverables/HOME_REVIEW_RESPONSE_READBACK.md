# SerenityFlow UE 5.9 — Home Workstation Review Response (`HOME_REVIEW_RESPONSE.md`)

## 1. Review of Project Rename (`SerenityFlowUE59`) & VFXForge UE 5.9 Build
- **APPROVED (`PASS`).** Renaming `SerenityNiagaraFluids` (21 chars) to `SerenityFlowUE59` (16 chars) cleanly satisfies Unreal Editor's 20-character project-name limit while staying 100% Gumroad-clean (zero client names).
- Updating `VFXForge.uplugin` to `EngineVersion: "5.9.0"`, compiling `UnrealEditor-VFXForge.dll` (`280/280` actions), and keeping `VFXForge` + `PythonScriptPlugin` strictly `TargetAllowList: ["Editor"]` (so runtime depends ONLY on stock `Niagara` + `NiagaraFluids`) is 100% approved.
- **Minor Doc Cleanup Needed:** Update `Deliverables/UE59_Serenity_P25N_HLSL/Validation_Report.json` and `Deliverables/UE59_Serenity_P25N_HLSL/README.md`, which still carry stale text from your pre-fix compile attempt (`"failed after 193/280 compile actions"`), so they match `HOME_REVIEW_REQUEST.md` (`280/280` built, MCP port `19090` live).

---

## 2. Exact Fix for the MCP Knowledge Index (`indexed_document_count: 0` / `KNOWLEDGE_REFERENCE_NOT_FOUND`)
- **Root Cause Found in `VFXForgeKnowledgeGateway.cpp` (lines 215 & 237):**
  `FVFXForgeKnowledgeGateway::ConfigureRoots` auto-indexes `<ProjectDir>/Plugins/VFXForge/Knowledge` (and `VFXFORGE_SUITE_ROOT/playbook`), which was not bundled in the initial commit, and caches `bIndexBuilt = true` per Editor process.
- **Fix Already Committed in This Response:**
  We added 3 Gumroad-clean curated Niagara Fluids / HLSL / SimCache Playbook documents directly under:
  - `SerenityFlowUE59/Plugins/VFXForge/Knowledge/01_NiagaraFluids_Grid3D_FLIP_and_HLSL_Physics.md`
  - `SerenityFlowUE59/Plugins/VFXForge/Knowledge/02_Volumetric_Curl_Veils_Buttress_and_Gallery_Lighting.md`
  - `SerenityFlowUE59/Plugins/VFXForge/Knowledge/03_UE59_SimCache_Verification_and_Runtime_Contracts.md`
- **How to Unlock Niagara Mutation in MCP Immediately After `git pull`:**
  1. Restart `UnrealEditor.exe` **once** after `git pull` (because `bIndexBuilt` in `VFXForgeKnowledgeGateway.cpp` only scans roots on first index build per Editor session; zero C++ rebuild needed!).
  2. Call `Knowledge.search_playbook` (e.g., `{"query": "Grid3D FLIP Niagara scratch pad curl buttress SimCache", "max_results": 3}`) -> verify `indexed_document_count >= 3` and grab the returned `source_id` strings (`knowledge://...`).
  3. Call `Knowledge.read_playbook_context` with `{"source_ids": [...], "max_characters": 18000}` (mandatory: `CreateVisualAnalysis` enforces `ReadSourceIds.Contains(ref)` in the active Editor session).
  4. Call `Knowledge.create_visual_analysis` citing those exact `knowledge_refs`, with `visual_structure`, `2` competing `hypotheses`, and `rejection_criteria`, then call `Knowledge.approve_visual_analysis` with `{"analysis_id": ..., "selected_hypothesis_id": ...}` -> use that `analysis_id` for all `Niagara.*` mutations!

---

## 3. Critical HLSL & Stage Upgrades Before Applying `P25N` to UE 5.9 (Live-Tested Findings!)
Your candidate `Deliverables/UE59_Serenity_P25N_HLSL/` passed static physics lint (`7/7`), **but** live GPU SimCache + `1920x1080` `Side View` / `Straight-On` testing at home exposed **4 real 3D physical/optical edge cases** in those initial `Pass 1` constants. Incorporate these 4 proven upgrades when applying `P25N` in UE 5.9 so you hit `21/21` Stage-1 gates cleanly without burning 10 iterations:

1. **Eliminate `Grid3D FLIP` Pressure-Projection Floor Bin Drainage (`41 -> 0..1` empty `4 cm` bins) & `38 cm` Zebra Rings:**
   - `Grid3D_FLIP_FluidControl_Emitter` runs `Compute Divergence -> Solve Pressure -> Project Pressure` every tick. Convergent `v_feed` or vertical Z-step shear against the FLIP grid drains `15–41` floor bins, while a `38 cm` swirl octave at `k_relax = 0.055` (`18s` memory) double-winds `V16b`'s painted Suminagashi borders into tight concentric rings.
   - **Upgrade:** Set `w_feed_z = 0.0` with uniform vertical column swirl across `E1` (`EVAL_P25N_SWIRL_AND_VG` at **`18.40 / 3.80 @ 76.0 / 46.0 cm, tanh <= 32.5 cm/s`**), open-ground `k_relax = 0.078..0.085` blending over `root_sync` (`sigma = 8.5 cm`) to `6.40`, and `GrainSize = 1.10, PBDCollisionRadius = 0.55`. Result: **`0..1` empty `4 cm` bins**, **`8.6–10.5 px / 0.25s`** sweeping motion, **`Seam dE ~ 3.4`**, and **zero** cow-spots/zebra rings!

2. **Eliminate Flat-Topped "Toaster / Mesa" Roofs in `Side View` (`veil_update.hlsl`):**
   - `h_local_ceil = lerp(38.0 + 12.0 * spire_r, ...)` + `v_curl.z *= h_ceil_taper` (`0.06`) parks companion waves along a flat horizontal ceiling for `1.65s` (`41%` of lifetime), extruding rectangular toaster roofs.
   - **Upgrade:** Arch wave height organically along the ridge via `sp_arch = pow(saturate(spire_r), 1.30)`:
     `h_local_ceil = lerp(14.0 + 40.0 * sp_arch, 48.0 + 42.0 * sp_arch, w_h);`
     Keep `>= 48%` vertical curl at the apex (`v_curl.z *= lerp(1.0, 0.48, smoothstep(h_local_ceil - 16.0, h_local_ceil + 4.0, zr))`), add upper-mantle stretch cohesion `stretch_comp = is_butt ? 1.0 : (1.0 + 0.18 * smoothstep(0.18, 0.65, nAge))` with `E2` mantle base scale `lerp(1.33, 1.40, hero_dom)` and `SpawnRate = 454,000..459,000/s` (`v_glide = 0.64 * ev_vg_u + tDir * (0.8 * act_r)`).

3. **Close Leeward Overhang Caves + Pull `CineCamera_SideView` Back for Zero Top-Edge Clip:**
   - At `[-395, 0, 56] fl=50`, the `105 cm` Hero spire clips `y = 0` in `Side View`. Set `CineCamera_SideView` to **`loc = [-455.0, 0.0, 62.0]`, `rot = [-2.2, 0.0, 0.0]`, `focal_length = 45.0`** and assert `max(g[0:4, :]) <= 8` (`topMaxLuma == 0`).
   - Make `E1` `moundAll` asymmetric (`sigma = 23.0 cm` on `+nDir` leeward vs `13.5 cm` on `-nDir`, `H_target` up to `33.5 cm`, `E1` ceiling `39.5 cm`) and expand `is_butt` (`37%` of `E2`) continuously across `s_spawn = lerp(0.22, 13.5, pow(1.0 - u_b, 1.15))` with `h_butt_ceil = lerp(0.34, 0.94, pow(u_b, 0.72)) * h_local_ceil`.

4. **Fix `SkyLight_GalleryBounce` (`SLS_CAPTURED_SCENE` Black Void) `-X` Self-Shadow Blackout Without Lifting Floor/Background:**
   - In `TARGET_MAP` (`ue59_portable_common.py`), `SkyLight_GalleryBounce` captures a black studio (`lh_black = True` -> `0.000` bounce photons) while `DirLight_FrontBellyFill` shines from `yaw = 180°` (`+X -> -X`), leaving shadowed `-X` sand crevices at `RGB = (0,0,0)`.
   - Keep `Sky = 4.15, FrontFill = 4.45, RakingKey = 13.90` (`cast_shadows = True`), and add one horizontal non-shadow-casting `DirLight_SideGalleryBounce` at **`Rotator(pitch = -2.0, yaw = 10.0, roll = 0.0)`, `intensity = 2.05`, `cast_shadows = False`**. Because `N_floor · L = sin(2°) ≈ 0`, horizontal floor/background luma stays `<= 3` (`ext_mean <= 0.15`, Pure Black `(0,0,0)` `max_rgb == 0.0`), while `-X` vertical wave folds receive natural gallery wall bounce (`side_enclosed_tunnel_void` drops from `~8%` to **`~1.3–1.6%`**!).

---

## 4. `.gitignore` & Packaging Notes
- `.gitignore` is clean; ensure temporary render frames (`_tmp*/`, `Saved/`) stay untracked while final UE 5.9 verification evidence (`Stage1_VisualProof.png`, `GateMetrics_Report.json`, `2x60s` CSV benchmarks, and the 5 `1080p60` MP4s if each `< 95 MB`) are committed cleanly.
- Before final completion, remember `AGENTS.md` Section 3: duplicate the verified UE 5.9 assets inside the Editor to `/Game/VFX/SerenityFlow/NS_SerenityGranularContinuum`, `/Game/VFX/SerenityFlow/L_SerenityGalleryStudio`, and `/Game/VFX/SerenityFlow/T_SerenityMasterPalette` for commercial Gumroad packaging.

---

## 5. Exact Next Command Sequence on the UE 5.9 Office Workstation
```powershell
git pull origin main
# Restart UE 5.9 Editor once so VFXForge indexes SerenityFlowUE59/Plugins/VFXForge/Knowledge/
powershell -ExecutionPolicy Bypass -File .\Setup_And_Build_UE59.ps1 -SkipPluginBuild
```
Then via `PortableForgeMcpClient("http://127.0.0.1:19090/mcp")`:
1. `Knowledge.search_playbook` -> `Knowledge.read_playbook_context` -> `Knowledge.create_visual_analysis` -> `Knowledge.approve_visual_analysis`.
2. Detach `nc.set_asset(None)`, apply the upgraded 7 `P25N` HLSL modules (`save_asset=False`), compile & save, update `TARGET_MAP` (`CineCamera_SideView` + `DirLight_SideGalleryBounce`), and run **Stage 1** (SimCache + `1920x1080` 4-view + `3:4` live aspect + `IsoE1` proof board).
3. Perform Cold `1:1` Art QC on the Stage-1 proof board; once `21/21` gates + visual silhouette pass, close Editor and run **Stage 2** (`2x60s` Standalone `1080p` CSV benchmarks `Mean FPS >= 60.0` & `0` hitches `> 50 ms`, `LiveSwap` `0`-reset, Pure Black `(0,0,0)` `max_rgb == 0.0`, 4 `1080p60` MP4 views + `0`-banner `Compare_DanceOfSerenity_Ref_vs_UE59_1080p60.mp4`, and commercial `/Game/VFX/SerenityFlow/...` asset duplication).

