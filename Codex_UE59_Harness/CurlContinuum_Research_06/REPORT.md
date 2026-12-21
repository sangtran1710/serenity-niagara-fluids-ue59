# Curl Continuum Research 06 — Structural Prototype Report

## Provenance

- Engine target `UE 5.9.0-61469031`
- Branch `ue59-handoff`
- Approved writer analysis `analysis-EBB6D6CF48A6C6BE45778FBD2D145744`
- Asset `/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06`
- Source rollback `/Game/VFX/SonatFlow/Research/NS_Scratch_UnifiedField_CrestRibbon`
- FastTrack was not modified

## Changes

- Duplicated the source System into a new research package.
- Added stock `/Niagara/Modules/Update/Forces/V2/CurlNoiseForce.CurlNoiseForce` to ParticleUpdate.
- Added stock `/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity` before the color module. The first attempted CurlNoiseForce insertion was rejected by the dependency gate because the solver was missing. The solver was added first and the force was then inserted successfully.
- No material, texture, flipbook, mesh, renderer, or atlas swap was made.

## Compile and stack inspection

- `inspect_niagara_system` reports `compile_outstanding = false`.
- ParticleUpdate stack contains `ParticleState`, `SP_P23_CurlVeilUpdate`, `SampleTexture`, `CurlNoiseForce`, `SolveForcesAndVelocity`, and `SP_P23_CurlVeilApplyColor`.
- `get_niagara_stack_issues` reports one inherited `RigidMeshCollisionQuery` warning. No dependency errors were reported.

## Runtime contract result

- Live-swap zero-reset continuity passed with ratio `0.9993684809538019`.
- The pure-black contract must be treated as **FAIL** despite the tool's aggregate `runtime_contracts_pass = true`. `max_simcache_black_rgb = 0.49000000953674316` and `max_white_response_rgb = 0.49000000953674316`, so black and white inputs are identical. The HDR preview result is `0`, which is the known unlit-preview false positive described in the anti-review.
- This copy is therefore research-only and is not approved for production or visual acceptance.

## Remaining gates

Neutral-grey isolated side/front inspection, direct HLSL liveness proof for `User.ColorTexture`, `SpawnUV`, `PhaseLife`, and alpha, SimCache overhang/speed measurement, alpha-duration measurement, texture swap in a lit studio, physics lint, and standalone performance remain outstanding.

- The inspection still shows EmitterSpawn and EmitterUpdate as NCS_Unknown with invalid VM executables even though the aggregate compile_outstanding flag is false. Cold-load/package readiness is therefore **UNPROVEN** and remains a blocking gate.
