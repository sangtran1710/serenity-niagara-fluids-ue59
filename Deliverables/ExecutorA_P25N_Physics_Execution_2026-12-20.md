# Executor A P25N Physics Execution Report

Date: 2026-12-20

## Scope

Scratch-only implementation in UE 5.9. Master P25N/P25M assets were not saved or changed.

## Approved hypothesis

`analysis-B315BFC443F5D600BB1DBDBB24CD9AA8`, selected hypothesis `H1_CENTERLINE_VOLUME`.

Playbook receipts consulted before mutation

- `knowledge://E:/VFXForge-Suite/playbook/03. Unreal Engine A-Z Reference/04. VFX & Simulation/04_Niagara_Simulation_Stage_Debugging.md`
- `knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Architecture/04_SimulationStagesDeepDive.md`
- `knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Knowledge/01_NiagaraFluids_Grid3D_FLIP_and_HLSL_Physics.md`
- `knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Knowledge/02_Volumetric_Curl_Veils_Buttress_and_Gallery_Lighting.md`

## Scratch assets and graph

- System `/Game/VFX/SonatFlow/Research/NS_P25N_OrganicCurlScratch.NS_P25N_OrganicCurlScratch`
- Emitter `/Game/VFX/SonatFlow/Research/NE_P25N_OrganicCurlScratch.NE_P25N_OrganicCurlScratch`
- Handle `CurlVolumeGPU`, ID `D580932047E6F0072FECC99F491FEC75`
- Simulation target `GPUComputeSim`, fixed bounds `(-120,-120,-20)` to `(120,120,140)`
- Simulation Stage `CurlRelaxationStage`, iteration source `Particles`, one iteration, execute `Always`
- Scratch HLSL modules `CurlCenterlineSpawn` and `CurlCenterlineUpdate`
- HLSL uses deterministic three-family scale bands, centerline S/arch coordinates, explicit Z depth pull, tapered sprite size and gradual alpha
- SpawnRate was changed in-memory from 10/s to 12000/s only to make the probe visible

## Validation

`compile_niagara_system` reported `compile_healthy=true`, `outstanding_compilation=false`.
`VFXReview.get_niagara_compile_diagnostics` reported `error_script_count=0`, `warning_script_count=0`, all VM/GPU scripts up to date.
`Niagara.get_niagara_stack_issues` reported `issue_count=0`, `error_count=0`, `warning_count=0`, `dependency_error_count=0`.

Raw diagnostic files

- `p25n_compile_niagara_system.json`
- `p25n_get_niagara_compile_diagnostics.json`
- `p25n_get_niagara_stack_issues.json`

## Captures

All captures used isolated preview, seed 42, `dt=1/60`, warmup 120, 31 frames, every 2 ticks.

- Front `Deliverables/ExecutorA_P25N_Scratch_2026-12-20/front/`
- Side `Deliverables/ExecutorA_P25N_Scratch_2026-12-20/side/`
- Vertical 3:4 `Deliverables/ExecutorA_P25N_Scratch_2026-12-20/vertical_3x4/`

The JSON report beside this document contains exact manifest SHA256 hashes and metrics.

## Honest art result

FAIL. The scratch demonstrates a pointed upper crest and measurable 3D side depth. The cluster remains a sparse, bright, wire-like airborne form with no ground bed or root bridge. It does not yet show a continuous ground-to-curl medium, gap-free granular volume, or reference-quality color/material treatment. The visible tip reads as a spike, not a natural granular pulled tip. The 3:4 frame has excessive black margins.

This is a topology/compile probe, not a candidate for merge or commercial packaging.

## Direct reference comparison

Compared the isolated captures against the project reference set listed in `02_PROJECT_RESET_SITUATION_AND_GOALS.md`, especially `References/ArtDirection_Notes_Dec20_Review/IMG_5812.png`, `IMG_5813.png`, `IMG_5814.png`, `References/ArtDirection_Notes_Dec19/Deneme.png`, `Deneme_13.png`, and the P26v3 lookdev preview. The scratch has a readable point, while the references require a continuous granular bed-to-curl body with dense interior coverage, layered color, and natural overhang shadows. The scratch fails those continuity, density, color, and framing comparisons.
