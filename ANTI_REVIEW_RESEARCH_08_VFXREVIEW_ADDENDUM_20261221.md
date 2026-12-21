# Research_08 checkpoint addendum

Date: 2026-12-21
Branch: `ue59-handoff`
Commit before this addendum: `13d2e52ad20d68dccd9eb16ff4db52fd74ba5ea5`

## Transient VFXReview capture

The live UE 5.9 bridge was confirmed on ports 8000 and 19090. An approved Knowledge analysis (`analysis-30F4E3414035F233AC6E48A05649DAA2`) was used to create a transient, unsaved review actor for `NS_CurlContinuum_Research_08` in `L_SonatFlow_Studio`. The actor was destroyed after capture and the asset remained unchanged.

- `get_niagara_compile_diagnostics` returned `compile_healthy=true`, `technical_validation_passed=true`, zero compile errors and zero warnings. One informational `SampleTexture` note remains.
- Front capture `D73BA49B46A3B49406C34A9FA52FFD96` recorded 12 continuous DesiredAge samples with GPU particle counts 402 through 13,602.
- Tight front capture `4387ADF64AC822929735CB82C20C85CC` used a 0.2 framing scale and still recorded the same active GPU counts.
- Both captures reported emitter-union bounds `[-500,-500,-100]..[500,500,500]` and rendered PNGs remain studio/grid dominated. No readable granular fold silhouette is visible. The visual gate therefore remains **FAIL**, with no visual pass claimed.
- `analyze_niagara_bounds` recommended even broader bounds. No bounds asset mutation was made because the current evidence does not justify changing the research asset.

Evidence is under `Codex_UE59_Harness/CurlContinuum_Research_07/vfxreview_*`.

## Gate update

| Gate | Status |
|---|---|
| Bridge/project/asset identity | PASS |
| Compile and stack diagnostics | PASS |
| Runtime black/white texture contract | PASS from saved control |
| Heightfield collapse warning | PASS on saved control |
| SimCache cavitation tearing | FAIL, saved control still reports tearing |
| Neutral-grey/color visual capture | FAIL, grid-dominated transient capture |
| Fade 2.5–3.5 s | UNVERIFIED |
| Performance >=60 FPS and no hitch | UNVERIFIED |
| Final 60 fps video and direct comparison | INCOMPLETE |

The goal remains incomplete. This capture resolved the prior world/bridge blocker enough to obtain real GPU particle-count evidence, while exposing a remaining bounds/visibility problem. It does not certify art quality, fade, or performance.

## Fade sweep addendum

A transient 15-sample sweep from 0.5 s through 5.0 s was captured with continuous DesiredAge simulation (`capture_id=3286A8D74916B3D68FD30988548BA18A`). GPU particle counts were active and rose from 11,202 to 89,600 as the emitter spawned. The PNGs contain an opaque composited alpha channel of 255 for every pixel. This channel cannot be treated as Niagara particle alpha, so the 2.5–3.5 s fade gate remains **UNVERIFIED**. No saved asset mutation was made.

The sweep is retained as evidence of the measurement limitation in `vfxreview_fade_*` files. It does not certify fade.

## Performance probe addendum

The live Stats bridge was queried ten times after transient review cleanup. Every sample reported approximately `frameMs=333.333 ms` and `gameThreadMs=1490.052 ms`, with GPU around `0.3 ms`. This is the previously observed quantized editor harness context, not a valid runtime frame-time measurement. The performance gate remains **UNVERIFIED** and the values are explicitly stored as invalid-harness evidence in `performance_invalid_harness_20261221.json`.

## Git checkpoint

Evidence commits were pushed on `ue59-handoff`. The latest synchronized checkpoint for this addendum is `50512c2ec8b6360ce7b164f00d86b6dcca354b4e`. `git rev-parse HEAD` equals `git ls-remote origin refs/heads/ue59-handoff`.

