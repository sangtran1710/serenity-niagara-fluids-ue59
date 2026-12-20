# Executor B V2 Validation — 2026-12-20

## Target rubric
Visual comparison uses only Deliverables/DanceOfSerenity_Reference_Analysis.md and the locked Dance of Serenity clean-crop target. Rejected WIP references are excluded.

## Capture evidence
All four manifests identify the in-memory scratch system /Game/VFX/SonatFlow/Research/NS_P25N_OrganicCurlScratch.NS_P25N_OrganicCurlScratch. No asset save was performed.

| View | Resolution | Frames/time | Coverage | Median optical speed | Edge metric | SHA256 |
|---|---:|---:|---:|---:|---:|---|
| Front | 1920x1080 | 31 / 1.0s | 0.04697–0.06355 | 43.58 px/s | 0 | cfbfd13aeb36ba7c94d038751305066c506be132f896d674502b631b2d2aea5f |
| Side | 1920x1080 | 31 / 1.0s | 0.06475–0.08729 | 35.21 px/s | 0 | 972820b47197928bba8cd4972ab1dfb3c161d3e529d44945b235981816220be9 |
| Square | 1080x1080 | 31 / 1.0s | 0.02679–0.03565 | 23.72 px/s | 0 | dd4d4040025e0be4524dd49a877ca01466fb490555da4eb6acb7a33c0fa21c1e |
| Vertical | 1080x1440 | 31 / 1.0s | 0.01589–0.02144 | 19.42 px/s | 0 | 11f72afcc629049856780e8d204f5a11141b0dc63dc356cbbdff549f147ac9df |

## Direct visual rubric

- **FAIL — continuous mineral bed.** Front and side frames show isolated bright wire-like strands and a second luminous bridge. Large black gaps remain between particle structures, unlike the target dense bed.
- **FAIL — filled curl cross-section.** The dominant upper shape is a thin streak/ribbon with detached dots. Interior pockets are missing-density holes, not crevice shadow.
- **FAIL — scale hierarchy.** Upper and lower formations read as similarly thin emissive strands. No convincing hero/companion/micro granular morphology.
- **FAIL — camera-ward tip.** A pointed upper silhouette exists, but no clear depth-projected sculpted tip.
- **FAIL — ground continuity.** GroundBridgeGPU appears as a separate bright horizontal band/bridge and does not merge into one dense shared medium.
- **FAIL — material response.** Frames are white/green luminous sprites, while the target is matte-to-satin colored granular material with self-shadowing.
- **FAIL — 3:4 composition.** Vertical frame leaves most of the canvas black and contains a small central formation.
- **PASS technical only — border clipping.** All four manifests report max edge touch ratio 0.
- **UNPROVEN — fade.** Each capture spans only 1 second and shows no decay window.
- **UNPROVEN — 60s performance.** No standalone 60-second CSV benchmark was produced.

## Live UE validation
The UE MCP bridge at 127.0.0.1:19090 reset/refused connection during this pass. Therefore compile, stack, SimCache and runtime probes were not freshly rerun for V2. Existing stale probe files must not be reused as V2 evidence.

## Decision
**NOT ACCEPTED.** Visual criteria fail against the true target. Technical edge metrics do not override the direct visual failures. SimCache, compile/stack, runtime contracts, fade and 60-second FPS remain unproven in this V2 pass. No master edit, save, commit or push was performed.
