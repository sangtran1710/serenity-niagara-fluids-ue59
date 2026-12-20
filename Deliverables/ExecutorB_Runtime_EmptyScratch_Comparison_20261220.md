# Executor B Runtime Comparison 2026-12-20

## Scope
Compared the scratch system and the existing master actor in the same UE 5.9 research world, same explicit straight-on camera, same 810x1080 Lit SceneCapture.

## Direct evidence
- Master capture: `Deliverables/MasterCapture_pipelinecheck_20261221.png`
- Scratch capture after activation and 2-second warmup: `Deliverables/ScratchCapture_warm2s_20261221.png`
- Scratch capture after 120 warmup ticks, 1/60 delta, and bounds scale 10: `Deliverables/ScratchCapture_warmbounds_20261221.png`
- Scratch 3:4 capture before warmup: `Deliverables/ScratchCapture_3x4_20261220.png`

## Runtime comparison
| Check | Master | Scratch |
|---|---|---|
| Same research world and camera | Yes | Yes |
| Niagara component active | Yes | Yes, confirmed by Python readback |
| Asset path | `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster` | `/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratch` |
| Direct rendered particles | Visible dense colored field | No visible particles in all captures |
| Compile state | UpToDate | UpToDate |
| Stack issues | 12 warnings in master | 0 errors, 0 warnings in scratch |
| Exposed User parameters | Present on master system family | 0 on scratch |

## Structural finding
Scratch is a copied H4 system with two CPU sprite emitters. Both emitter topologies report `instance_resolved=true`, but their parent references remain `/Game/VFX/SonatFlow/Research/NE_H4_CPU_CurlField` and `/Game/VFX/SonatFlow/Research/NE_H4_Ground`. The system compiles and reports no stack issues, yet its runtime output is empty. The master produces visible output under the same capture path, so camera and SceneCapture are not the cause.

## Verdict
NOT ACCEPTED. Scratch has no direct visual output and cannot be evaluated for dense ground carrier, hero curl, tip, crevice shadow, holes, motion, fade, or performance. No master asset was edited and no commit or push was made.
