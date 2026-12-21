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

## Live bridge rerun
- Bridge remained reachable during a fresh compile, SimCache baseline probe, and runtime texture contract check.
- Forced compile returned `compile_healthy=true` with all five Research_08 scripts `NCS_UpToDate`.
- Read-only stack issue audit returned zero errors and zero warnings. It reported one informational `SampleTexture` note only.
- Saved-control SimCache remains unchanged at speed p50/p90 `50.646/65.035 cm/s`, 12 holes, tearing `true`, overhang `0.4444`, and heightfield warning `false`.
- Runtime texture contract rerun passed with continuity `1.0`, pure-black zero-lift, black RGB `0`, rendered HDR black RGB `0`, and white contrast.
- The fade gate remains unverified because the stack exposes lifetime state but no authoritative alpha-vs-time capture was available.

## Fade read-only inspection
- `SP_CurlCleanSpawn` has only a hidden `Particles.UniqueID` dependency and no lifetime/alpha control input.
- `ParticleState` confirms lifetime handling and `Kill Particles When Lifetime Has Elapsed=true`, but its Lifetime input is computed by a custom graph and the probe schema does not expose alpha over time.
- `Color` returned zero inputs in the live module query, so the current read-only evidence cannot certify a 2.5–3.5 second end-of-life alpha fade. The fade gate remains **UNVERIFIED**, and no mutation was attempted.

## Continuation cycle — tip A/B, rollback, and actor binding
- The approved `tip_lift_048` A/B was applied in memory with `save_asset=false` and compiled successfully. Candidate SimCache measured holes `9`, overhang `0.4348`, speed p50/p90 `53.694/64.914 cm/s`, and `single_valued_heightfield_collapse_warning=true`. It was rejected against the saved control because overhang fell from `0.4444` and the heightfield warning regressed to true.
- UnrealEditor was closed with `bDiscardUnsavedChanges=true` and relaunched with the SerenityFlowUE59 project. The saved control was re-probed after restart and returned holes `12`, tearing `true`, overhang `0.4444`, heightfield warning `false`. Runtime texture contract remained pass with continuity `1.0`.
- The active studio world contains the Research_08 asset and an editor actor with component tick enabled, but the component bounds remain `[-1,1]` and `inspect_niagara_components` cannot measure live particles. Deterministic capture with this actor remains low-coverage studio-grid output and is not accepted as a visual pass.
- A tick-enabled capture produced 30 frames, coverage `0.0782`, optical speed `0.937 px/s`, and edge-clean output. It is retained as diagnostic evidence only.
- After restart the saved ParticleUpdate module resolves as `SP_CurlCleanUpdateFresh004`, with hidden dependencies on `Particles.Age`, `Particles.Lifetime`, and `Particles.Color`. `ParticleState` has lifetime kill enabled, but no authoritative alpha-vs-time measurement exists. Fade remains **UNVERIFIED**.
- Goal remains incomplete. No Research_06, FastTrack, material, texture, mesh, renderer, or production asset was mutated.
