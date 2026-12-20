# UE 5.9 scratch centerline experiment

## Results

- Created `/Game/VFX/SonatFlow/Research/NS_Scratch_Centerline_Test` as a separate Niagara System.
- Copied both authored emitter instances from the master with `save_asset=false`, preserving the master.
- Added `SP_Centerline_Test` to the scratch `Serenity_CurlVeils` ParticleUpdate stack.
- Injected a compact centerline HLSL node with 13 typed inputs and 8 outputs.
- Scratch compile passed. `compile_healthy=true`, zero compile errors and zero compile warnings.

## Save blocker

Saving the copied system failed because the cross-system emitter copy retained private references to the master System-local scratch scripts such as `SP_P23_CurlVeilApplyColor` and `SP_P23_CurlVeilUpdate`. UE correctly rejected the package with an illegal private-object reference. No master asset was saved or changed.

## Decision

The crash-prone mutation path is now isolated and the HLSL itself compiles in a scratch graph. The next implementation must duplicate the dependent System-local Scratch Pad scripts into the scratch system, or build a clean standalone emitter with no private master references, before capture. Directly saving the current copied system is rejected.
