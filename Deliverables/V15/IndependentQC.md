# Independent QC — V15 Scratch
Date: 2026-12-21
Engine constraint: UE_5.9
Scope: read-only review of all eight V15 captures and V15 raw compile/stack evidence. No engine writes, asset saves, commits, or pushes.

## Evidence inspected
- `V15/color_portrait/{front,side}/frame_0000.png` and manifests
- `V15/color_square/{front,side}/frame_0000.png` and manifests
- `V15/grey_portrait/{front,side}/frame_0000.png` and manifests
- `V15/grey_square/{front,side}/frame_0000.png` and manifests
- `V15/*/40_compile_niagara_system.json`
- `V15/*/41_get_niagara_stack_issues.json`
- `V13/master_394.png` timed target extraction
- locked granular-cloth cover `References/ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg`

## Verdict
**FAIL — technically healthy scratch, visually not a Stage Goal pass and not mergeable.**

V15 is populated and materially more readable than the previous empty/strand scratches. The captures show dense colored or grey particles with broad mound-like fields and a central spiral/ring. They still do not match the locked target's sculpted granular cloth anatomy.

## Direct visual findings
### Front/portrait and square
- The field reads as a large rectangular particle sheet with visible straight/box-like outer bounds. The target reads as a continuous bed of irregular folds without a rectangular emitter boundary.
- The central feature is a flat spiral/ring depression with a rounded loop. It lacks a thick lifted sheet/tube with a coherent outer silhouette, deep inner crevice, and tapered pulled tip.
- Color bands are broad and stripe-like. The target's color variation follows ridges, folds, and depth across a matte granular surface.
- The portrait front has an isolated bright hook-like speck cluster at the inner lower-left curl. This reads as a detached local artifact rather than a continuous tip.
- The visible particle points remain individually sparse with black interstitial gaps. The granular-cloth reference has tightly packed near-uniform grains that read as a continuous surface.

### Side views
- The side silhouette is a low flat mound with a long horizontal ridge and a separate rounded/domed particle cluster behind it. The target requires raised folds emerging from the bed with clear camera-ward extension.
- No slender S-curved pulled tip is visible. The ridge ends bluntly and returns to the bed as a broad band.
- The side view lacks convincing 3D fold thickness and crevice occlusion. It reads as layered particle sheets rather than a sculpted continuous medium.
- Some particles spill below the main mound in the color and grey square side captures. Their isolated lower specks are not target-like fade tips.

### Grey isolation
Grey captures confirm the issues are geometric rather than color-only. The same broad sheet, ring depression, blunt ridge, and detached upper dome remain with color removed.

## Measured capture facts
Thresholded direct-image coverage at RGB > 0.03, computed from each frame:

| Capture | Resolution | Coverage | Bounding box | Manifest active coverage | Edge max |
|---|---:|---:|---|---:|---:|
| color portrait front | 810x1080 | 51.83% | (55,80)-(750,998) | 36.22% | 0 |
| color portrait side | 810x1080 | 19.58% | (0,436)-(809,792) | 16.73% | 0.0222 |
| color square front | 1080x1080 | 59.42% | (74,20)-(1000,1001) | 43.56% | 0 |
| color square side | 1080x1080 | 17.95% | (62,402)-(1022,805) | 15.91% | 0 |
| grey portrait front | 810x1080 | 48.22% | (55,80)-(750,998) | 31.82% | 0 |
| grey portrait side | 810x1080 | 19.05% | (0,436)-(809,791) | 15.59% | 0.0208 |
| grey square front | 1080x1080 | 55.98% | (74,28)-(1000,1001) | 38.92% | 0 |
| grey square side | 1080x1080 | 17.46% | (62,402)-(1022,798) | 15.04% | 0 |

Coverage and edge metrics do not establish target anatomy or product viability.

## Raw compile and stack
All four raw compile files identify `/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV15.NS_DenseGroundCarrier_HeroCurlScratchV15` and report `compile_healthy=true`, `outstanding_compilation=false`. All four stack files identify the same V15 asset and report `issue_count=0`, `error_count=0`, `warning_count=0`, `dependency_error_count=0`. This is a technical pass for compile/stack only. No SimCache, runtime contract, fade, or 60-second performance evidence is present in this QC.

## Gate status
| Gate | Result |
|---|---|
| UE_5.9 asset identity | PASS |
| Compile health | PASS |
| Niagara stack issues | PASS |
| Dense continuous carrier | FAIL visual anatomy |
| Filled hero curl / deep crevice | FAIL |
| Camera-ward tapered tip | FAIL / not visible |
| Scale hierarchy | FAIL / unproven |
| Granular-cloth continuity | FAIL, visible gaps and point-sheet read |
| Detached droplets / spill | FAIL, isolated clusters and lower spill visible |
| Fade behavior | UNPROVEN, single frame per view |
| SimCache | UNPROVEN |
| Runtime contracts | UNPROVEN |
| 60-second performance | UNPROVEN |
| Stage Goal merge | **FAIL** |

## Root cause
The V15 graph now produces a dense particle field and passes structural compile/stack checks, but its representation remains a broad sheet/ring topology with insufficient volumetric fold anatomy. The missing causal elements are a persistent bed-to-fold carrier, thick cross-section, deep crevice occlusion, distinct hero/companion/micro scales, and a camera-ward tapered tip. This is a representation/formation problem rather than a material color or scalar polish issue.

## Final decision
Reject V15 for Stage Goal and commercial packaging. Stop iteration on color/grey scalar polish. The next implementation must prove the fold topology and tip carrier in grey isolation before any further material work.
