# Executor B V5 Validation — 2026-12-21

## Scope
Independent read-only validation of scratch system `/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV5` against the locked Dance of Serenity target and the Stage Goal. No master assets were modified. No commit or push was made.

## Evidence inspected
- `Deliverables/V5_Isolated_3x4/frame_0000.png`
- `Deliverables/V5_Isolated_3x4/CaptureManifest.json`
- `Deliverables/ExecutorA_V5_Scratch_Result_20261221.md`
- Locked target map and prior reference analysis available in the project handoff

## Direct visual verdict
**FAIL**

The isolated 3:4 frame is a black field containing thin, bright line-like strands, including one detached dot. It does not read as a dense ground carrier or a filled 3D hero curl. There is no visible granular bed, no filled curl cross-section, no deep crevice shadow, no clear large/small formation hierarchy, and no single continuous medium connecting ground to curl. The camera-ward tip requirement is not met as a readable sculpted tip.

The measured active coverage is `0.0465272` with mean luma `0.0169352`. These values are consistent with a sparse line representation rather than a dense carrier.

## Technical status

| Gate | Result | Evidence |
|---|---|---|
| 3:4 capture at 810x1080 | PASS technical | CaptureManifest.json, edge touch ratios all 0 |
| Niagara module compile | PASS technical | Executor A reports both final Scratch Pad modules compiled |
| Stack cleanup | PASS technical | Executor A reports inherited AddVelocity, Color, and SolveForcesAndVelocity disabled |
| Dense ground carrier | FAIL | Direct frame inspection |
| Filled 3D hero curl | FAIL | Direct frame inspection |
| No detached droplets | FAIL | Detached dot visible |
| No interior holes | FAIL / unproven | Curl is a line, so filled-volume criterion cannot be evaluated as pass |
| Continuous ground-to-curl medium | FAIL | Direct frame inspection |
| Deep crevice shadow | FAIL | No filled crevice visible |
| SimCache | BLOCKED | Structural visual failure makes further acceptance invalid |
| Runtime contracts | BLOCKED | Structural visual failure makes further acceptance invalid |
| 60 FPS benchmark | BLOCKED | Structural visual failure makes further acceptance invalid |
| Front, side, 1:1 captures | BLOCKED | Stage stops after structural failure |

## Decision
Stage Goal is **NOT ACCEPTED**. This is a representation failure. Stop scalar tuning. The next design must change the representation to a genuinely filled volume or carrier with an explicit ground-to-curl cross-section before validation resumes.
