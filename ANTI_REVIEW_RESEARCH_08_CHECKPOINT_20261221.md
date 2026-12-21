# Research_08 Checkpoint — UE59 Bridge and Gate Status

Date: 2026-12-21
Branch: `ue59-handoff`
UE: `5.9.0-61469031`

## Verified in this checkpoint
- Git branch is `ue59-handoff`, synchronized at `f7df4d1` before this checkpoint.
- UnrealEditor PID `27640` is alive.
- MCP listeners are live on `127.0.0.1:8000` and `127.0.0.1:19090`.
- Standard UE bridge project is `SerenityFlowUE59/SerenityFlowUE59.uproject`.
- Research_08 resolves at `/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08`.
- Clean ParticleUpdate has ParticleState, disabled Color, SolveForcesAndVelocity, and one active SP_CurlCleanUpdateFresh.
- ParticleState exposes lifetime state and Kill Particles When Lifetime Has Elapsed=true. Exact 2.5–3.5 second fade is not certified by this read-only inspection.

## Gate status remains honest

| Gate | Status |
|---|---|
| Research-only scope | PASS |
| Compile scripts | PASS |
| Runtime black/white texture contract | PASS |
| Heightfield collapse warning | PASS on saved control |
| SimCache cavitation | FAIL, tearing=true and 12 holes |
| 3D curl visual match | FAIL, no readable fold silhouette |
| Neutral-grey / color-flow | FAIL, actor binding unreliable |
| Fade 2.5–3.5 s | UNVERIFIED |
| Performance >=60 FPS / hitch | UNVERIFIED |
| Warning-free cold load | UNVERIFIED |
| Final video/evidence package | INCOMPLETE |

This checkpoint does not mark the goal complete. Next work is an authoritative fade probe followed by valid ticking-world visual and performance capture. No asset mutation was made.
