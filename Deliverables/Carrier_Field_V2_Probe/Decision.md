# H2 Carrier Field V2 decision

- Approved Knowledge analysis: `analysis-E88D125740FF34BC7B6D28B5FB01339E`
- Consulted receipts
  - `E:\FX Art Insane\VFXForge-Suite\playbook\00. Meta\EFFECT_RECIPE_INDEX.json`
  - `E:\FX Art Insane\VFXForge-Suite\playbook\03. Unreal Engine A-Z Reference\04. VFX & Simulation\13_Niagara_Ribbon_Construction.md`
  - `E:\FX Art Insane\VFXForge-Suite\playbook\02. VFX Field Guide & Masterclass\Field Guide\09. Build Gameplay Trail Ribbon VFX.md`
  - `SerenityFlowUE59/Plugins/VFXForge/Knowledge/01_NiagaraFluids_Grid3D_FLIP_and_HLSL_Physics.md`
  - `SerenityFlowUE59/Plugins/VFXForge/Knowledge/02_Volumetric_Curl_Veils_Buttress_and_Gallery_Lighting.md`
  - `SerenityFlowUE59/Plugins/VFXForge/Knowledge/03_UE59_SimCache_Verification_and_Runtime_Contracts.md`
  - `Codex_UE59_Harness/Tools/verified-techniques.json`

## Material gate
`M_SonatFlow_LitGrainSprite` was inspected before renderer assignment. It is `BLEND_Masked`, DefaultLit, `used_with_niagara_sprites=true`, and `used_with_niagara_ribbons=false`. It was rejected for the Ribbon probe. Scratch therefore used the native Ribbon material only for topology testing.

## Candidate results
- `NS_H2_Carrier_Field_V2C` compiled successfully, but side capture shows tangled loops with top-edge clipping and detached ground.
- `NS_H2_Carrier_Field_V2D` compiled successfully, but front capture shows sparse loop strands and side/top clipping. It does not provide gap-free ground-to-curl continuity.
- `NS_H2_Carrier_Field_V2` produced a thin vertical line in front and a white capsule in 3:4. It has no ground anchors or readable hierarchy.
- Fresh active-world baseline captures are technically non-black, but still show the old mound and blunt folds. They are evidence-only and fail art QC.

## Decision
FAIL. No carrier candidate is eligible for integration. Master was not mutated, saved, committed, or pushed. Slow fade, SimCache trajectory, long-duration motion, and standalone 60-second 1080p >=60 FPS remain unproven or failed.
