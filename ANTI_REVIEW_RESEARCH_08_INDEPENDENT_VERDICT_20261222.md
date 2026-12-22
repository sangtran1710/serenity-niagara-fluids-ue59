# ANTI-REVIEW RESEARCH_08 — INDEPENDENT VERDICT (`2026-12-22`)

- **Reviewer Role:** Principal Real-Time Fluid Simulation Architect (UE 5.9 / Niagara / HLSL) & Senior Fine-Art Digital Installation Art Director
- **Branch:** `ue59-handoff`
- **Target Commit Reviewed:** `decfa3b681de0e1a056c46286072bf6f07cef71b` (`decfa3b`)
- **Remote Sync Check:** `git rev-parse HEAD` == `git ls-remote origin refs/heads/ue59-handoff` == `decfa3b681de0e1a056c46286072bf6f07cef71b` (Verified exact match prior to writing this report)
- **Reviewed Primary Asset:** `/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08` (`1,058,170 bytes`)
- **Reference Comparison Target:** *Dance of Serenity* (Yuma Yanagisawa) — `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`, `References/Ref_Annotated_Deneme.jpg`, `References/ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg`

---

## 1. Git Synchronization & Target Commit Verification

- Clean fast-forward pull from `5ab99b4` to `decfa3b681de0e1a056c46286072bf6f07cef71b` (`493 files changed, 49,042 insertions(+), 10,559 deletions(-)`).
- No pre-existing committed files modified by this review. Untracked `SerenityNiagaraFluids/` folder (legacy local artifact) was left untouched.
- **Note on report provenance:** `ANTI_REVIEW_RESEARCH_08_FINAL_CHECKPOINT_20261222.md` accurately lists `2a458caca4edc1220b33c7c3b8aeabb865935315` as the checkpoint before `decfa3b`. All forensic findings below are verified strictly against the committed `.uasset`, C++ source diff, JSON telemetry, and PNG captures at `decfa3b`.
- **Environment Scope Note:** UE `5.9.0-61469031` was NOT re-launched solely to conserve session budget because decisive binary HLSL, shader-material, JSON telemetry, and captured PNG defects already definitively determine `REJECTED` (`technical_qc: FAIL`, `art_qc: FAIL`). Cold-load editor re-verification and live re-capture remain explicitly marked `INCOMPLETE` where applicable.

---

## 2. Executive Summary

**Research_08 (`decfa3b`) is categorically `REJECTED` on both Technical QC and Artistic QC.**

While the Executor deserves credit for honestly reporting several open failures (`cavitation`, `visual`, `fade`, `performance`, `missing video`), direct binary forensics inside `NS_CurlContinuum_Research_08.uasset` and the VFXForge C++ diff uncovered **five critical root-cause defects that are far worse than the summary report describes**:

1. **Fake Overhang & Zero Ground Bed (Architectural Failure):** `SP_CurlCleanSpawn` spawns particles onto **6 separated diagonal floating sine curves** (`z = 8.0 + 24.0*layer + 24.0*sin(t*π) + 8.0*t`, `layer = 0..5`) hovering `8–160 cm` in mid-air with **no ground bed whatsoever**. The reported `multi_layer_overhang_ratio = 0.4444` is a **geometry artifact of stacking 6 parallel floating sheets 24 cm apart**, not volumetric fluid overturning!
2. **Upward Rocket Bias, Not Organic Curl Advection:** `SP_CurlCleanUpdateFreshHLSL` uses a periodic trigonometric field with a massive constant upward bias **`+1.15 + 0.32*(0.5 + 0.5*sin(q.x + q.y))`** (`~50–65 cm/s` mostly `+Z`), blowing particles away from the floating ribbons into empty air (`z_p10 = 47.8 cm`, `z_p50 = 104.2 cm`, `z_p90 = 155.5 cm`).
3. **Wrong Material (Unlit Additive Default Sprite):** The sprite renderer still uses **`/Niagara/DefaultAssets/DefaultSpriteMaterial`** (Additive, Unlit, zero depth-write, zero studio shadows, zero DitherTemporalAA), causing white additive blowout (`max_white_response_rgb = 14.664` HDR in `runtime_contract_24000_final_20261221.json`).
4. **Fade Gate Is Actually `FAIL`, Not Merely `UNVERIFIED`:** Binary HLSL proves **`OutLifetime = 3.4` seconds** and **`fade = 1.0 - clamp((tt - 0.78) / 0.22, 0.0, 1.0)`**, giving an actual fade duration of only **`0.22 × 3.4 = 0.748 seconds`** (3.3×–4.7× shorter than the required `2.5–3.5s`), implemented by shrinking **`Out_OutSpriteSize = float2(1.04 * fade, 1.04 * fade)`** to zero (polka-dot shrink anti-pattern) while leaving `OutColor = float4(1, 1, 1, 1)` untouched!
5. **Plugin Transactional Safety Regression:** The committed diff in `SerenityFlowUE59/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeNiagaraStructureOperations.cpp` disabled **`UndoLastEdit(*System)` (`const bool bRolledBack = false;`) in 17 places** and introduced a **no-op pin-guard loop** (`if (!Linked || !Linked->GetOwningNodeUnchecked()) continue;` immediately followed by `WritePin->BreakAllPinLinks()`).

---

## 3. Evidence Integrity Audit

| Evidence Artifact | Validity | Reason / Finding |
|---|---|---|
| `Codex_UE59_Harness/CurlContinuum_Research_07/simcache_24000_final_20261221.json` | **VALID (proves FAIL)** | Live SimCache probe reports `simcache_probe_pass: false`, `23,602` particles, `12` interior cavitation holes, `cavitation_tearing_detected: true`, `sprite_overlap_ratio: 0.578` (sparse non-overlapping dots), `optical_flow_measured: false`, `temporal_autocorrelation: []`. |
| `Codex_UE59_Harness/CurlContinuum_Research_07/vfxreview_front_control_12_Frame.png`, `vfxreview_front_tight_12_Frame.png`, `vfxreview_fade_15_Frame.png` | **INVALID for Visual QC / Fade QC** | Visually inspected directly: all three show only an empty grey grid floor, purple wireframe bounds, a camera gizmo icon, and a giant orange UE warning banner (*"Multiple directional lights are competing to be the single one used for forward shading..."*) with zero readable granular silhouette. |
| `Captures_Research08_20261221/frame_0000.png` & `Captures_Research08_tick_20261221/frame_0029.png` | **INVALID for Visual QC** | `frame_0000.png` is 100% pitch black (`0,0,0`); `frame_0029.png` shows only a flat empty dark grey diamond floor plane. |
| `vfxreview_fade_alpha_analysis.json` | **INVALID for Fade QC** | Reports `alpha_mean: 255.0` across all 15 frames because it read composited viewport PNG alpha instead of Niagara `Particles.Color.A` / `SpriteSize`. |
| `performance_invalid_harness_20261221.json` & `work/performance_pie_120.out` | **INVALID for Performance QC** | `frameMs` is quantized at **`333.333 ms` (`3.000 FPS`)** across 120/120 samples while `gpuMs` is `~0.29–0.33 ms` — classic signature of **Unreal Editor background CPU throttling (`bUseLessCPUWhenInBackground` / `3 FPS` cap)** or a stuck background editor session, not real gameplay frame timing. |
| `runtime_contract_24000_final_20261221.json` | **PARTIAL / Caveated** | `continuity_ratio: 1.0`, `max_simcache_black_rgb: 0`, `max_white_response_rgb: 14.664` are real SimCache/contract numbers, **but** `max_rendered_hdr_black_rgb: 0` is uninformative without confirmed studio lighting, and `14.664` HDR indicates additive over-bright stacking under `DefaultSpriteMaterial`. Also `NS_CurlContinuum_Research_08.uasset` contains `SampleTexture` with an `Importance Sampling` info note, and no visual side-by-side swap proof (black vs palette in lit studio) is committed. |
| `vfxreview_compile_diag_now.out` | **INVALID (Error output)** | Contains `UNSUPPORTED_META_TOOL` error JSON instead of compile diagnostics (though `compile_24000_final_20261221.txt` does show valid `NCS_UpToDate` for 5 scripts). |
| `ANTI_REVIEW_RESEARCH_08_STATUS.md` | **Corrupted/Binary encoding flag** | Detected as non-standard text/binary byte sequence by UTF-8 reader tool (`30,080` bytes). |
| `Deliverables/` (`60 FPS` video + target comparison) | **MISSING** | Zero Research_08 video, side-by-side comparison board, or deliverable PNGs committed under `Deliverables/`. |
| `work/` (`~400+` scratch `.py`/`.out` files) | **Repository hygiene defect** | Hundreds of raw scratch scripts/logs dumped directly into tracked `work/`. |

---

## 4. Independent Gate Verdicts (G01–G12)

| Gate | Verdict | Claim (Executor) | Evidence & Independent Verification | Discrepancy / Root Cause | Required Action |
|---|---|---|---|---|---|
| **G01 Cold-load compilation** | **`INCOMPLETE`** | `PASS` (`compile_healthy=true`) | `compile_24000_final_20261221.txt` shows 5 scripts `NCS_UpToDate` during an active session; `vfxreview_compile_diag_now.out` failed with `UNSUPPORTED_META_TOOL`. | Executor never demonstrated clean cold-load compilation from a fresh Editor launch on committed `decfa3b` without prior cache; `ANTI_REVIEW_RESEARCH_08_CHECKPOINT_20261221.md` itself leaves warning-free cold load `UNVERIFIED`. | Run fresh Editor launch → read `VFXReview.get_niagara_compile_diagnostics` via `call_tool` (not root meta-tool) and commit full output. |
| **G02 True 3D curl-advection** | **`FAIL`** | `PARTIAL` (3D SimCache trajectory) | Extracted directly from `NS_CurlContinuum_Research_08.uasset` (`SP_CurlCleanUpdateFreshHLSL`): `cx=0.5*cos(q.y)-cos(q.z); cy=-0.5*sin(q.z)-cos(q.x); cz=-0.5*sin(q.x)-cos(q.y)+1.15; tip=float3(0,0,0.32*(0.5+0.5*sin(q.x+q.y)))`. | Not a multi-scale organic curl-potential fluid from a sand bed; it is a single-scale periodic trig field with a hard **`+1.15` to `+1.47` upward rocket drift** that blows particles upward into empty space from 6 floating ribbons. | Replace with true multi-octave 3D divergence-free curl advection anchored to a persistent granular ground bed. |
| **G03 Speed p50/p90** | **`INCOMPLETE`** | `50.646 / 65.035 cm/s` | `simcache_24000_final_20261221.json` reports `speed_p50=50.646`, `speed_p90=65.035` on `23,602` particles. | Telemetry comes from the broken upward-drifting `DefaultSpriteMaterial` ribbon asset (`z_p10=47.8 cm`, `z_p50=104.2 cm`). Numbers are arithmetically real, **but** no `temporal_autocorrelation` or multi-window sampling (`t=2,4,6,8s`) exists, and the speed represents vertical escape velocity rather than horizontal/overturning curl flow. | Re-measure speed p10/p50/p90/p99 after replacing the simulation architecture and adding a ground bed. |
| **G04 Multi-layer overhang** | **`FAIL`** | `PARTIAL` (`overhang=0.4444`) | `SP_CurlCleanSpawn` HLSL: `layer = floor(a*6.0); z = 8.0 + 24.0*layer + 24.0*sin(t*π) + 8.0*t`. | **`0.4444` overhang is FAKE.** It is purely caused by spawning **6 disconnected floating sine curves separated by 24 cm vertically** (`z = 8..160 cm`). There is zero volumetric rolling or overturning of a connected fluid sheet. | Eliminate stacked floating ribbons; achieve overhang (`>= 0.12–0.25`) strictly via genuine 3D overturning advection of a single continuous medium. |
| **G05 Cavitation / tearing** | **`FAIL`** | `FAIL` (12 holes, tearing=true) | `simcache_24000_final_20261221.json`: `interior_cavitation_hole_bins: 12`, `occupied_bins: 561/1024 (54.8%)`, `empty_bins: 463 (45.2%)`, `sprite_overlap_ratio: 0.578` (`1.04 cm` diameter vs `1.80 cm` spacing). | Only `23,602` alive particles (`SpawnRate=24,000 × 3.4s` max should be `~81.6k–90k` steady-state, confirming the SimCache probe ran before steady-state ~`1.0s` warmup!) — far too sparse to form granular cloth. | Scale GPU particle budget to `1.0M–1.8M` alive particles with `sprite_overlap_ratio >= 1.2–2.0`, uniform grain size (`<= 1.25x`), and verify `0` cavitation holes at steady state (`t >= 5s`). |
| **G06 Heightfield collapse** | **`INCOMPLETE`** | `PASS` (`warning=false`) | `simcache_24000_final_20261221.json`: `single_valued_heightfield_collapse_warning: false`. | False-confidence pass: a stack of 6 floating ribbons spaced `24 cm` apart trivially avoids a single-valued heightfield warning while having **zero fluid folding**. Must be re-evaluated on a true connected medium. | Re-run after replacing the 6-ribbon spawn hack with a continuous ground-to-curl medium. |
| **G07 Neutral-grey front/side** | **`FAIL`** | `FAIL / UNVERIFIED` | Inspected `vfxreview_front_control_12_Frame.png`, `vfxreview_front_tight_12_Frame.png`, `Captures_Research08_tick_20261221/frame_0029.png`. | Zero readable granular silhouette; frames show empty studio grid floor, wireframe bounds box, camera gizmo, and orange ForwardShadingPriority light warning. No neutral-grey side capture exists. | Switch to a lit depth-writing granular material (`DefaultLit` + `Masked` + `DitherTemporalAA`), configure studio lighting (`ForwardShadingPriority`), fix framing, and capture real front & side grey views. |
| **G08 Color-flow / texture swap** | **`INCOMPLETE`** | `PASS` (`continuity=1.0`, `black=0`) | `runtime_contract_24000_final_20261221.json` shows `continuity_ratio: 1.0`, `max_simcache_black_rgb: 0`, `max_white_response_rgb: 14.664`. | Numeric `SampleTexture` binding exists, **but** rendered HDR white blowout (`14.664`) comes from additive unlit `DefaultSpriteMaterial`; no visual lit studio screenshot proves `User.ColorTexture` swaps cleanly without resetting or altering silhouette, and no `SpawnUV` pigment advection video exists. | Validate `User.ColorTexture` swap inside a lit studio capture using a `DefaultLit` granular material (not unlit additive) with side-by-side black/white/palette proof. |
| **G09 Fade (`2.5–3.5s`)** | **`FAIL`** *(upgraded from Executor's `UNVERIFIED`)* | `UNVERIFIED` (opaque PNG alpha) | Binary HLSL in `NS_CurlContinuum_Research_08.uasset`: `OutLifetime = 3.4; tt = In_Age / max(In_Lifetime, 0.05); fade = 1.0 - clamp((tt - 0.78) / 0.22, 0.0, 1.0); Out_OutSpriteSize = float2(1.04 * fade, 1.04 * fade); OutColor = float4(1,1,1,1);`. | **Decisively FAILS the `2.5–3.5s` fade requirement on two counts:** (1) Actual fade duration is only **`0.22 × 3.4 = 0.748 seconds`**; (2) It shrinks `SpriteSize -> 0` (polka-dot shrink) instead of fading `ParticleColor.A` via `DitherTemporalAA` over `2.5–3.5s`. | Extend lifetime accordingly (`>= 8–12s` or continuous loop), drive `Particles.Color.A` smoothly from `1.0 -> 0.0` over the final `2.5–3.5s`, wire `DitherTemporalAA` in the material, and prove via SimCache `Color.A` histogram + `2x` closeup 60fps video. |
| **G10 Performance / hitch** | **`INCOMPLETE`** | `UNVERIFIED` (invalid `333.333 ms`) | `performance_invalid_harness_20261221.json` & `work/performance_pie_120.out`: `120/120` samples pinned at `333.333 ms` (`3.000 FPS`), `gpuMs = 0.29–0.33 ms`. | Invalid harness measurement: Unreal Editor background throttle (`t.MaxFPS=3` / `bUseLessCPUWhenInBackground`) capped frame time at `333.333 ms`. Must benchmark in **foreground Standalone Game (`1920×1080` / `3:4`)** with raw CSV frametime. | Run real Standalone Game benchmark (focused window, `60s`, `>= 3600` frames) with raw CSV, reporting `Mean FPS`, `P95`, `Max`, and `hitches > 50 ms`. |
| **G11 Video / visual comparison** | **`FAIL`** | `MISSING` | Zero MP4 video and zero side-by-side reference comparison under `Deliverables/` for `Research_08`. | Missing mandatory 60fps motion video (6–8s), unique-frame check, and direct comparison against `TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`. | Render and commit `60 FPS` `3:4` straight-on, 3/4, side, and 2x tip-closeup videos + clean 1:1 comparison board against `TARGET_01`. |
| **G12 Warning audit** | **`FAIL`** | `INCOMPLETE` | Live `vfxreview_front_control_12_Frame.png` displays giant orange viewport warning (`Multiple directional lights are competing to be the single one used for forward shading...`). `vfxreview_compile_diag_now.out` returned `UNSUPPORTED_META_TOOL`. `SampleTexture` retains info note. Plugin C++ (`VFXForgeNiagaraStructureOperations.cpp`) disabled `UndoLastEdit` in 17 sites. | Clear studio lighting warning, fix the `VFXForge` plugin regression (`UndoLastEdit` disabled + no-op `WritePin` loop), run proper `VFXReview.get_niagara_compile_diagnostics`, and capture cold-load log. | Restore `UndoLastEdit(*System)`, fix `WritePin` safe unlink (`BreakLinkTo` valid targets only), assign `ForwardShadingPriority` on directional lights in studio map, and commit clean warning audit log. |

---

## 5. Direct Artistic Anti-Review (vs. *Dance of Serenity*)

| Artistic Criterion | *Dance of Serenity* Target | Research_08 (`decfa3b`) Actual | Assessment |
|---|---|---|---|
| Organic granular fluid continuity | Dense, velvety mineral sand flowing as one unified living continuum | Sparse dots (`23.6k` alive, `overlap=0.58`) spawned on 6 detached floating ribbons | **FAIL** |
| Ground-to-curl material emergence | Smooth 3D curls lifting seamlessly from a breathing granular sand bed | **Zero ground bed** (`z` starts at `8–160 cm`, rises to `48–156 cm`) | **FAIL** |
| True volumetric rolling & overturning | Sculpted asymmetric S-folds curling over deep self-shadowed cavities | Unlit additive sprites drifting upward on trig waves (`+1.15` bias) | **FAIL** |
| Multi-layer curl interaction | Large hero folds + meso/micro secondary curls + `25–35%` calm bed | 6 uniform floating ribbons spaced `24 cm` apart | **FAIL** |
| Silhouette complexity & asymmetry | Sharp tapered tips pulled toward the camera (`+Z`) | Unreadable / invisible in every captured PNG | **FAIL** |
| Material density & granular readability | Crisp, non-overlapping lit mineral grains with self-shadowing | `/Niagara/DefaultAssets/DefaultSpriteMaterial` (unlit additive blowout `14.66 HDR`) | **FAIL** |
| Motion coherence & temporal evolution | Slow organic curling & evolution over `8–15s` | Constant vertical escape velocity, dying abruptly after `3.4s` (`0.75s` size shrink) | **FAIL** |
| Color-flow continuity | Rich watercolor mineral pigments advected along trajectories | No rendered color-flow proof; white additive blowout | **FAIL** |
| Cavitation, tearing, artifacts | Near-zero interior holes | `12` interior cavitation holes, `45.2%` empty bins, giant orange viewport warning | **FAIL** |
| Overall fine-art visual quality | Museum-grade digital sculpture | **Unpresentable diagnostic prototype (no readable render)** | **FAIL** |

---

## 6. Final Verdict

```json
{
  "technical_qc": "FAIL",
  "art_qc": "FAIL",
  "final_approval": "REJECTED"
}
```

---

## 7. Root-Cause Analysis

1. **Tooling & Environment Burnout Replaced Art Direction:** Excessive effort went into fighting `SetScratchPadCustomHlsl` crashes, `VFXForge` schema changes, `Editor` background `3 FPS` throttling, and `VFXReview` viewport framing — leading to a desperate stripped-down `6-ribbon + trig drift + DefaultSpriteMaterial` placeholder inside `Research_08` that visually regressed below even earlier checkpoints.
2. **Unsafe Plugin Workaround Left Behind:** Disabling `UndoLastEdit(*System)` (`const bool bRolledBack = false;`) at 17 sites in `VFXForgeNiagaraStructureOperations.cpp` silently breaks transactional rollback safety for future Niagara graph mutations.
3. **Unverified Assumption About Fade & Overhang:** Relying on `simcache_probe` scalar outputs (`overhang = 0.4444`, `heightfield_warning = false`) without visually inspecting the actual spawn HLSL and rendered pixels masked the fact that overhang came from 6 floating ribbons and fade was a `0.748s` size shrink.

---

## 8. Blockers & Missing Evidence

- **Missing:** Any readable lit granular render (`front`, `side`, `3/4`, `2x tip closeup`) of `Research_08`.
- **Missing:** `60 FPS` MP4 video (`6–8s+`, `3:4`) and direct comparison board against `TARGET_01`.
- **Missing:** Valid foreground Standalone Game benchmark CSV (`1080p` / `3:4`).
- **Missing:** Cold-load `VFXReview.get_niagara_compile_diagnostics` output (via `call_tool`).
- **Missing:** True `Particles.Color.A` fade histogram over `2.5–3.5s` final life window.
- **Broken Tooling Safety:** 17 disabled `UndoLastEdit(*System)` rollbacks + no-op `WritePin->LinkedTo` guard loop in `VFXForgeNiagaraStructureOperations.cpp`.

---

## 9. Prioritized Corrective Actions (`P0 / P1 / P2`)

### P0 (Fix Immediately Before Any New Simulation Work)
1. **Restore Plugin Safety in `VFXForgeNiagaraStructureOperations.cpp`:**
   - Revert all 17 `const bool bRolledBack = false;` edits back to `const bool bRolledBack = UndoLastEdit(*System);`.
   - Fix the `WritePin->LinkedTo` no-op loop around lines `4205–4211`: copy `LinkedTo`, unlink only valid peers (`if (Linked && Linked->GetOwningNodeUnchecked()) WritePin->BreakLinkTo(Linked);`), and clear invalid dangling pointers cleanly. Move `HlslNode->PostEditChangeProperty(PropEvent)` prior to `AllocateDefaultPins()` and wiring so pins are not reallocated after linking.
   - Rebuild `SerenityFlowUE59Editor` with `-NoUBA` while Editor is closed.
2. **Stop Iterating on `Research_08`'s Broken 6-Ribbon DefaultSpriteMaterial Placeholder:**
   - Replace `/Niagara/DefaultAssets/DefaultSpriteMaterial` with a **lit, depth-writing `Masked` granular sprite material** wired with `ParticleColor.A -> DitherTemporalAA -> OpacityMask` (no additive unlit blowout!).
   - Fix studio directional light `ForwardShadingPriority` to eliminate the giant orange viewport warning.

### P1 (Core Simulation & Visual Gates)
3. **Replace `SP_CurlCleanSpawn` + `SP_CurlCleanUpdateFreshHLSL` with a True Ground-to-Curl Medium:**
   - Continuous breathing granular bed (`Z ≈ 0`, `25–35%` calm negative space) integrated seamlessly with multi-scale divergence-free 3D curl advection (no constant `+1.15` upward rocket bias, no 6 disconnected floating ribbons!).
   - Increase particle count to `1.0M–1.8M` alive GPU particles with uniform `SpriteSize` (`<= 1.25× GrainSize`, `sprite_overlap_ratio >= 1.2`) and `0` interior cavitation holes.
   - Drive real `2.5–3.5s` `Particles.Color.A` fade-out at end-of-life (no `SpriteSize -> 0` polka-dot shrink).
4. **Produce Valid Foreground Visual & Performance Evidence:**
   - Render `front`, `side`, `3/4` neutral-grey and color views, `6–8s` `60 FPS` `3:4` MP4 + `2x` tip fade closeup MP4, and `TARGET_01` side-by-side comparison into `Deliverables/`.
   - Run Standalone Game benchmark in **foreground** (disable editor background 3 FPS cap) with raw CSV frametimes (`Mean FPS >= 60`, `0` hitches `> 50 ms`).

### P2 (Repository Hygiene)
5. Move/delete raw scratch dumps from tracked `work/` (`~400+` `.py`/`.out` files) into gitignored `_tmp_work/`, keeping only reproducible harness scripts under `Codex_UE59_Harness/<Version>/` and clean deliverables under `Deliverables/<Version>/`.
6. Fix encoding of `ANTI_REVIEW_RESEARCH_08_STATUS.md` if kept for historical reference.

---

## 10. Exact Commands to Close Open / Incomplete Gates

```powershell
# 1. Verify clean cold-load compile (after Editor restart, via MCP call_tool)
# Tool: VFXReview.get_niagara_compile_diagnostics  args: {"asset_path": "/Game/VFX/SonatFlow/Research/<AssetName>"}

# 2. Rebuild VFXForge plugin after restoring UndoLastEdit + safe WritePin unlink (Editor CLOSED)
& "D:\08_UnrealEngine\UE_5.9\Engine\Build\BatchFiles\Build.bat" SerenityFlowUE59Editor Win64 Development -Project="E:\FX Art Insane\serenity-niagara-fluids-ue59\SerenityFlowUE59\SerenityFlowUE59.uproject" -NoUBA -WaitMutex

# 3. Foreground Standalone Game benchmark (NOT background editor 3 FPS cap)
& "D:\08_UnrealEngine\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe" "E:\FX Art Insane\serenity-niagara-fluids-ue59\SerenityFlowUE59\SerenityFlowUE59.uproject" /Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25 -game -windowed -ResX=1920 -ResY=1080 -nosound -unattended -ExecCmds="t.MaxFPS 0; stat unit; csvprofile start; ..."

# 4. Verify git remote synchronization after committing new Deliverables/
git rev-parse HEAD
git ls-remote origin refs/heads/ue59-handoff
```
