# Integration Brief — Serenity Curl Continuum UE5.9

## Scope

Create a new research-only Niagara copy for `/Game/VFX/SonatFlow/Research` on UE `5.9.0-61469031`, branch `ue59-handoff`. Preserve `NS_FastTrack_UnifiedField_CrestRibbon_Test` and `NS_Scratch_UnifiedField_CrestRibbon` as rollback references. Keep one writer. Do not touch production, V18, or start V19. FastTrack remains unapproved until a fresh writer analysis is approved.

## Verified handoff facts

- Branch is `ue59-handoff` at HEAD `67bf0a7`.
- FastTrack anti-review `09_ANTI_REVIEW_OF_8F86DAB_FAST_TRACK.md` is Overall Art FAIL, Technical FAIL, Integration RESEARCH-ONLY.
- The candidate is a static, nearly single-valued ribbon with almost all particles below 5 cm/s, negligible overhang, a disconnected `User.ColorTexture` path, no alpha fade, and cold-load compile-pending state.
- No material, texture, flipbook, mesh, renderer, or sprite-atlas swap is authorized for this prototype.

## Playbook receipts consulted

1. `E:\FX Art Insane\VFXForge-Suite\playbook\00. Meta\EFFECT_RECIPE_INDEX.json`
   - Router match `caustic_volumetric_flow` for curl/flow/advection concepts.
   - Related `portal_vortex_ribbon` and `ocean_river_flowmap` routes were checked as secondary context.
2. `E:\FX Art Insane\VFXForge-Suite\playbook\02. VFX Field Guide & Masterclass\Field Guide\04. ...` equivalent curated notes
   - `06. Applied Concepts\77. Flow Mapping và Advection Texture - Giả Lập Dòng Chảy Nước và Dung Nham.md`
   - `02. Visual Physics\03. Tính chất vật chất (Lỏng, Khí, Plasma).md`
   - `05. Production Cases\22. Niagara CPU-GPU Simulation & Renderer Contract.md`
   - `09. Agent Recipes\12. Procedural Caustic and Volumetric Energy Flow Material.md`
3. `E:\FX Art Insane\VFXForge-Suite\skills\vfx-reference-art-qc\knowledge\verified-techniques.json`
   - `TECH_NIAGARA_HLSL_0012` — bounded curl, dt-invariant damping, soft clipping, balanced vertical flux, and PBD depth-shear limits.
   - `TECH_NIAGARA_SIMCACHE_0013` — SimCache overhang, half-space, motion, and clean-delivery gates.
   - `TECH_SHADER_0010` — bounded internal ripple and texture precision guidance.
   - `TECH_DCC_UE5_0011` — UE5 shading boundary and pixel animation audit.

## Uncovered gap

The routed caustic and flow-map cards describe pixel/material flow approximations and do not prescribe a complete 3D granular Niagara curl-advection continuum with camera-ward pulled tips. The implementation therefore uses the verified Niagara HLSL physics constraints and the UE5.9 Simulation Stage capability documented in the repository's Niagara research notes. Any claim beyond those receipts remains a prototype hypothesis until SimCache and direct neutral-grey inspection verify it.

## Prototype design

- Use one GPU emitter and one existing sprite renderer. No resource swap.
- Replace the static heightfield-like update behavior in the research copy with a bounded, divergence-free curl-inspired 3D velocity field. Integrate with `lerp(vel, target, 1-exp(-k*mask*DeltaTime))` and soft-limit speed with `tanh`.
- Use multi-scale masks for one hero fold, secondary meso curls, and a calm bed target of 25–35% of the composition. Keep the velocity field continuous and avoid hard floor/crest clamps that force a single-valued surface.
- Preserve particle grain size within `0.95x–1.15x User.GrainSize`. Any overhang must come from 3D advection, not sprite enlargement.
- Store `SpawnUV` at particle birth. Sample `User.ColorTexture` through that locked coordinate without adding `TimeIn` to pigment. Keep `PhaseLife` live and drive a `2.5–3.5 s` alpha fade at end of life.
- Remove unused collision/grid parameters only after the structural prototype is independently plausible and the writer analysis remains approved.

## Validation order

1. Read-only inspect the new copy and confirm no material/texture/mesh/renderer changes.
2. Compile and confirm all System/Emitter/Particle scripts are `NCS_UpToDate`.
3. Inspect neutral-grey side and front views in isolation. Reject flat bottoms, square clipping, or DXT5/banding artifacts.
4. Inspect compiled HLSL/metadata for live `User.ColorTexture`, `SpawnUV`, `PhaseLife`, and alpha.
5. Run SimCache overhang and speed checks, then runtime black/white texture swap in lit studio, alpha fade, physics lint, neutral-grey/color captures, flow, and standalone performance.

## Acceptance thresholds for this prototype

- `multi_layer_overhang_ratio >= 0.12` on the SimCache probe.
- Meaningful motion with a substantial fraction above 5 cm/s while preserving a 25–35% calm bed.
- `max_simcache_black_rgb <= 0.0001` for black texture input, with white input visibly different and no reset.
- End-of-life fade spans 2.5–3.5 s and remains visible in compiled metadata.
- No particle size multiplier above `1.15x User.GrainSize`.
- No promotion or production integration from this research copy.
