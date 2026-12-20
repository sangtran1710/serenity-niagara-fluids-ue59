# Executor A V5 Scratch Result — 2026-12-21

## Scope
Scratch-only `/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV5` in UE 5.9. No master assets, commit, or push changed.

## Playbook receipt
Approved Knowledge analysis `analysis-E3BCF60846A1D0C1E58D45940D3F94DD` was used. Prior handoff recorded consultation of `04_SimulationStagesDeepDive.md`, `NiagaraProductionPlaybook.md`, and `05_NiagaraParametersAndCollectionsArchitecture.md`. AGENTS named filesystem playbook paths were unavailable and this gap was disclosed in handoff.

## Build actions
- Added exactly one Scratch Pad HLSL module to `GroundCarrierCPU` (`GroundCarrierVolume`) and `HeroCurlCPU` (`HeroCurlVolume`). Both reported `compile_status=compiled`.
- Disabled inherited `AddVelocity`, `Color`, and `SolveForcesAndVelocity` on both emitters using exact stack indices and script paths. `save_asset=false` preserved scratch-only state.
- Deterministic isolated capture at 810x1080, warmup 60, dt 1/60, seed 42.

## Evidence
- Frame: `Deliverables/V5_Isolated_3x4/frame_0000.png`
- Manifest: `Deliverables/V5_Isolated_3x4/CaptureManifest.json`
- Capture metrics: four-edge clean, coverage 0.0465272, mean luma 0.0169352, optical speed 0 for single frame.

## Art verdict
FAIL. Direct frame inspection reads as thin bright line strands with a detached dot and black empty field. There is no dense ground carrier, no filled 3D hero curl cross-section, no crevice shadow, and no continuous granular medium. This is a structural representation failure. Stop scalar tuning. A new representation is required, such as volumetric mesh/ribbon/volume-field or a properly filled cross-section carrier, before further acceptance gates.
