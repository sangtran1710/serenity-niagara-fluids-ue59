# Executor B V6 Validation — 2026-12-21

## Evidence
- `Deliverables/V6_Isolated_3x4/frame_0000.png`
- `Deliverables/V6_Isolated_3x4/CaptureManifest.json`

## Direct visual verdict
**FAIL**

The isolated 3:4 frame is dominated by a blown-out white central glow and a single straight diagonal line. A detached short line remains at upper-left. The image contains no readable dense ground carrier, no hero curl, no filled 3D cross-section, no deep crevice shadow, and no camera-ward sculpted tip. Ground and curl do not form one continuous granular medium. The central bloom obscures shape and prevents meaningful comparison with the Dance of Serenity target.

## Metrics observed
- Resolution `810x1080`
- Active coverage `0.5560951`
- Mean luma `0.1335321`
- P95 luma `0.7253177`
- Max edge touch ratio `0.1594907` on the left edge
- Centered centroid approximately `(0.4996, 0.4999)`
- Single-frame optical speed `0`

The increased coverage is mostly a radial glow and does not represent filled granular volume.

## Acceptance matrix

| Criterion | Result |
|---|---|
| Dense ground carrier | FAIL |
| Filled hero curl | FAIL |
| Deep crevice shadow | FAIL |
| Slender camera-ward tip | FAIL |
| No detached droplets or fragments | FAIL |
| No interior holes | FAIL / unproven |
| Continuous ground-to-curl medium | FAIL |
| Formation scale hierarchy | FAIL |
| 3:4 technical capture | PASS technical, art FAIL |
| Compile and stack | UNPROVEN in this QC pass |
| SimCache | BLOCKED by structural visual failure |
| Runtime contracts | BLOCKED by structural visual failure |
| 60 FPS | BLOCKED by structural visual failure |

## Decision
Stage Goal is **NOT ACCEPTED**. Root cause remains representation failure. The V6 representation is a line and overexposed glow, not a filled carrier/curl medium. Stop scalar tuning and redesign the representation before further validation.
