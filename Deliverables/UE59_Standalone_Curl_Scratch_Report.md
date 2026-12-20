# UE 5.9 Standalone Curl Organic Scratch — 2026-12-20

## Scope

Created an isolated Niagara system at `/Game/VFX/SonatFlow/Research/NS_CurlOrganic_Standalone_01` in UE 5.9. The master system was not modified.

## Provenance fix

The earlier copied-system experiment could not be saved because it retained private System-local scripts from the master. This scratch uses three fresh default sprite emitters (`CurlLarge`, `CurlMedium`, `CurlSmall`) and therefore has no cross-system private references.

## Technical evidence

- System creation succeeded with three emitters.
- A System-local Scratch Pad module `OrganicSpawn_CurlLarge` was created.
- Minimal Custom HLSL compiled successfully and was saved.
- `get_niagara_compile_diagnostics` returned `compile_healthy=true`, `error_script_count=0`, `warning_script_count=0`.
- Native deterministic capture completed at 1080×1440.
- Capture metrics were `four_edge_clean=true`, `max_edge_touch_ratio=0`, `mean_active_coverage=0.05999`, `median_optical_speed_px_per_sec=193.46`.

## Visual result

The capture is technically valid but visually inadequate. It shows a single bright rounded vertical slab over the ground plane. It does not yet meet the organic curl, depth hierarchy, tip, continuous ground-flow, or color-separation goals.

Evidence

- `Deliverables/Standalone_3x4/frame_0000.png`
- `Deliverables/UE59_Scratch_Centerline_Test_Report.md`

## Decision

This scratch is a provenance and compile-success checkpoint only. It is not a visual pass and is not eligible for commit or push. The next implementation should use a clean standalone emitter graph with explicit particle spawn and update ordering, then re-capture before any SimCache, runtime-contract, or performance claims.
# 2026-12-20 follow-up

- Re-read the standalone emitter stack before mutation. All three emitters use CPU simulation with `SpawnRate`, default sprite renderer, and System-local spawn scratch modules.
- Re-authored `OrganicSpawn_CurlLarge` with a deterministic UID-driven 3D centerline and explicit `Position`, `Color`, and `SpriteSize` outputs.
- Compile and save succeeded. Deterministic `1080×1440` capture stayed border-clean.
- The wider centerline test produced dispersed dots and a central slab. It remains an art fail, so that mutation was reverted to the denser prior centerline version.
- Current scratch is still a technical experiment only and is not eligible for merge.
# Follow-up multi-formation experiment

- Added fresh System-local HLSL nodes to `CurlMedium` and `CurlSmall` with independent deterministic UID fields.
- Both nodes compiled and saved. System compile remained healthy.
- Capture stayed border-clean, but the image became sparse disconnected points. It does not form a continuous sand body and fails the reference comparison.
- This experiment is rejected as an art candidate. No master asset was touched and no merge/push is authorized.
## H4 candidate readback

Re-captured `/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField` on UE 5.9 at front, side and vertical 3:4. Compilation and asset residency were healthy. The direct images show a tall opaque pillar plus a thin diagonal ribbon. This candidate has clearer topology than the standalone sprite scratch, but still fails front-facing formation readability, depth hierarchy, root continuity, and organic sand volume. It is reference evidence only and is not a merge candidate.
