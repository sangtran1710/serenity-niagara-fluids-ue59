# Executor B V8 Stage Goal Validation
Date: 2026-12-21
Engine constraint: UE_5.9 only
Scope: read-only validation of newest V8 scratch captures. No master mutation, save, commit, or push.

## Evidence inspected
- `Deliverables/DanceOfSerenity_Reference_Analysis.md`
- `References/00_REFERENCE_MAP_READ_FIRST.md`
- `Deliverables/V8_P0Y0/CaptureManifest.json`, `V8_P0Y90/CaptureManifest.json`, `V8_Top_3x4/CaptureManifest.json`, `V8_Top_Lit_3x4/CaptureManifest.json`
- First meaningful frame `Deliverables/V8_Top_3x4/frame_0000.png`
- Black frames `V8_P0Y0/frame_0000.png`, `V8_P0Y90/frame_0000.png`, `V8_Top_Lit_3x4/frame_0000.png`

## Visual result
**FAIL — not eligible for Stage Goal or merge.**

The only non-black V8 frame is `V8_Top_3x4/frame_0000.png` at 810x1080. It contains a thin white centerline/strand crossing a larger loop-like strand. The representation is sparse sprite/line geometry on a pure-black field. There is no dense ground carrier, filled granular cross-section, coherent ground-to-curl continuity, deep crevice shadow, layered matte color, or large/companion/micro scale hierarchy. The lower turn ends as a blunt U-shaped return. Small detached specks are visible near the left interior and right tip. The long diagonal strand is detached from the main curl and reads as an isolated droplet/line artifact.

Image metrics from direct pixel inspection (threshold RGB > 0.02): coverage 4.404%, bounding box x=0..699, y=189..762, seven connected components. Largest component 36,577 px, secondary 1,422 px, plus five small components. This fails the reference requirement that the frame read as one continuous dense mineral bed with crevice shadow rather than empty black gaps.

The three other V8 captures are effectively black. Their manifests report `max_rgb=0`, `active_coverage=0`, and `mean_abs_frame_delta=0`. They cannot provide visual proof.

## Technical diagnostics
No fresh UE MCP compile/stack response tied to `NS_DenseGroundCarrier_HeroCurlScratchV8` is present in the V8 deliverables. Existing root diagnostics are stale or for other assets. `get_niagara_compile_diagnostics_live.json` is an invalid-argument response. `get_niagara_compile_diagnostics.json` targets `NS_H4_CPU_CurlField` and reports cached compile healthy but `overall_healthy=false` with two stack dependency errors (`AddVelocity` in `CurlFieldCPU` and `GroundFieldCPU`, unmet `SolveForcesAndVelocity`). `GetStackIssues.scratch.json` reports zero issues but has no V8 asset identity. These files do not constitute fresh V8 technical evidence.

## Gate table
| Gate | Result | Evidence |
|---|---|---|
| True target lock | PASS | Reference analysis and map read |
| First meaningful frame exists | PASS | V8_Top_3x4 frame 0000 |
| Dense continuous ground carrier | FAIL | 4.404% sparse coverage, black gaps |
| Filled hero curl / crevice shadow | FAIL | Thin strands only, no filled cross-section |
| Tip anatomy and slow fade | FAIL/UNPROVEN | Blunt U return, detached specks, one-frame captures |
| Detached droplets / holes absent | FAIL | Detached line and small components |
| Compile and stack | UNPROVEN | No fresh V8-tied diagnostics |
| SimCache/runtime/performance | UNPROVEN | No V8 evidence |

## Decision
**V8 rejected.** Root cause is representation/renderer integration and insufficient volumetric occupancy, not a scalar polish issue. Do not merge or package. A next candidate must first prove a dense carrier and filled hero cross-section in isolated neutral-grey capture, then add tip/fade and color layers, followed by fresh UE_5.9 compile/stack, SimCache, runtime-contract, and 60-second evidence.
