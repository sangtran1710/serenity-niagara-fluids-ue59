# Executor A P25N Physics Execution V2 Report

Date: 2026-12-20

## Scope

Scratch-only V2 on UE5.9. No saved master, no commit, and all mutations used `save_asset=false`.

## Topology change

Added `GroundBridgeGPU` to the existing scratch system. It uses the same three plume scale families and centerline XY field as `CurlVolumeGPU`, but stays within the low ground band (`z≈5..9`) and uses larger overlapping sprites to bridge the lower curl root. `CurlVolumeGPU` retains its one-iteration `CurlRelaxationStage` and explicit camera-ward Z centerline.

## Graph and assets

- System `/Game/VFX/SonatFlow/Research/NS_P25N_OrganicCurlScratch.NS_P25N_OrganicCurlScratch`
- `CurlVolumeGPU` handle `D580932047E6F0072FECC99F491FEC75`
- `GroundBridgeGPU` handle `4BAD1246440D48BAB43B54BB4D5B9C79`
- `CurlRelaxationStage`, `Particles`, 1 iteration, `Always`
- Fixed bounds `(-120,-120,-20)` to `(120,120,140)`
- GroundBridge scratch modules `GroundBridgeSpawn` and `GroundBridgeUpdate`
- In-memory spawn rates `CurlVolumeGPU=12000/s`, `GroundBridgeGPU=24000/s`

## Validation

Compile diagnostics report `compile_healthy=true`, `outstanding_compilation=false`, `error_script_count=0`, `warning_script_count=0` for both GPU emitters and the Simulation Stage. Stack inspection reports `issue_count=0`, `error_count=0`, `warning_count=0`, `dependency_error_count=0`.

Raw diagnostics are in `p25n_compile_niagara_system.json`, `p25n_get_niagara_compile_diagnostics.json`, and `p25n_get_niagara_stack_issues.json`.

## Captures

All captures are isolated previews with seed 42, `dt=1/60`, warmup 120, 31 frames, every 2 ticks.

- Front `Deliverables/ExecutorA_P25N_Physics_Execution_V2_2026-12-20/front/`
- Side `Deliverables/ExecutorA_P25N_Physics_Execution_V2_2026-12-20/side/`
- 3:4 `Deliverables/ExecutorA_P25N_Physics_Execution_V2_2026-12-20/vertical_3x4/`
- 1:1 `Deliverables/ExecutorA_P25N_Physics_Execution_V2_2026-12-20/square_1x1/`

The adjacent JSON report includes manifest SHA256 and coverage/optical metrics.

## Honest art assessment

FAIL. The new bridge intersects the lower cluster, which is an improvement over the detached V1 probe. The visible result is still a bright luminous slab with airborne wire-like strands and scattered droplets. It does not read as one continuous granular ground-to-curl medium. The 3:4 frame remains under-filled with excessive black margins. Hero/medium/small hierarchy and a pointed crest are visible, but material and color are not reference quality. This remains a scratch topology probe and is not mergeable.
