# UE 5.9 Forge MCP live readback

## Scope
This report records the post-restart MCP recovery and read-only topology verification. No asset mutation, commit, or push is claimed.

## Engine and endpoint
- Engine: `C:/Users/sang.tran/Epic Games/UE_5.9/Engine/Binaries/Win64/UnrealEditor.exe`
- Project: `SerenityFlowUE59/SerenityFlowUE59.uproject`
- Forge MCP: `http://127.0.0.1:19090/mcp`
- Built-in Unreal MCP: `http://127.0.0.1:8000/mcp`
- Verified Forge server: `VFX Forge 0.2.1`

## Live system readback
Asset: `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster`

Read-only inspection confirmed these live stages.

- `Grid3D_FLIP_FluidControl_Emitter` owns the Grid3D FLIP control and simulation stages.
- `Serenity_CurlVeils` owns the lifted visual pass.
- Particle Update module: `SP_P23_CurlVeilUpdate`
- Exact scratch module path: `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster.NS_Research_P25_IntegratedSerenityMaster:SP_P23_CurlVeilUpdate`
- Exact Custom HLSL node title: `P23Curl Veil Update`
- Current graph has 5 nodes and 1 Custom HLSL node.
- Current graph exposes 25 module inputs and writes position, previous position, velocity, UV, sprite size, veil data, and alive state.

## Compile evidence
- Forced compile completed successfully.
- `compile_healthy=true` and `error_script_count=0`.
- One GPU compute warning remains in the current master readback.
- Native stack/DI validation reports `stack_error_count=0`, `stack_warning_count=24`, `technical_validation_passed=false`.
- This is a validation FAIL for release. It is not evidence of visual or runtime success.

## Knowledge gate
Approved analysis: `analysis-72AA8F95445CE26B69189A8F99536240`
Selected hypothesis: `CENTERLINE`

Playbook receipts read in the current Forge session.

- `SerenityFlowUE59/Plugins/VFXForge/Knowledge/01_NiagaraFluids_Grid3D_FLIP_and_HLSL_Physics.md`
- `SerenityFlowUE59/Plugins/VFXForge/Knowledge/02_Volumetric_Curl_Veils_Buttress_and_Gallery_Lighting.md`
- `SerenityFlowUE59/Plugins/VFXForge/Knowledge/03_UE59_SimCache_Verification_and_Runtime_Contracts.md`

## Mutation decision
No Custom HLSL mutation was attempted after restart. The exact target is now known, but the existing graph uses a large authored HLSL body with 25 declared inputs. A smaller payload that omits those bindings would risk destroying the graph contract and reproducing the earlier crash. The next mutation must use the full declared input/output contract, detach `NS_SonatOrganicFluidFlow_Hero`, compile once, then run stack, SimCache, native 3:4, isolated 1:1 and runtime checks.

## Release status
`BLOCKED`

Reasons are the existing 24 stack warnings, one GPU compute warning, and missing new centerline render, SimCache, native 3:4, and >=60 FPS evidence.
