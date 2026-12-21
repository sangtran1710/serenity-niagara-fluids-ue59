# Fast-Track Goal — Unified Field Crest Ribbon

Date: 2026-12-21

## Objective

Move the current scratch prototype toward a target-relevant integrated test quickly while preserving rollback and avoiding V18 churn. The near-term milestone is a visually reviewable copy-only test that improves multi-scale curl, bed density, and one or two interacting folds.

## Scope

- Engine: Unreal Engine 5.9.0-61469031
- Branch: `ue59-handoff`
- Baseline: `/Game/VFX/SonatFlow/Research/NS_Scratch_UnifiedField_CrestRibbon`
- Work asset: a separate copy-only research asset under `/Game/VFX/SonatFlow/Research/`
- Single UE writer
- No V19 label, no V18 scalar edits, no master-level edits, no production promotion

## Fast-track visual targets

1. Preserve the current continuous crest ribbon and calm bed.
2. Add readable large-, meso-, and small-scale curl variation without creating six tube-like jets.
3. Increase bed density while preserving roughly 25–35% calm negative space.
4. Introduce one or two connected fold interactions along the depth axis.
5. Keep the mineral palette restrained and avoid neon bands, detached airborne speckle, flat bottoms, and porous gaps.

## Gates

### Required before visual review

- Niagara compile PASS with no errors or warnings
- Physics lint PASS with zero errors/warnings and no folding
- Neutral-grey front/side 1:1 inspection
- Color diagnostic with edge normalization documented

### Required before any production decision

- Runtime contract checks including zero simulation reset on `User.ColorTexture` swap and strict black output for a pure-black texture
- Flow diagnostic
- Standalone 1080p / 3:4 performance gate at mean FPS >= 60 with zero hitches > 50 ms
- Direct comparison against the positive Dance of Serenity target

## Current baseline receipts

- Compile: UpToDate, no errors/warnings
- Physics lint: PASS, `min_det_j=0.349020010394`, folding fraction `0`
- Color diagnostic: 360 frames at 60 FPS, `flow_warped_gray_d1=0.7630103023`
- Baseline remains research-only and is the rollback reference

## Stop conditions

Stop and revert the test copy if a round horn, detached airborne layer, porous gap, flat-bottom clipping, strong red/neon stripe, or major calm-bed loss appears.

## Playbook receipts consulted

- `E:/VFXForge-Suite/playbook/00. Meta/EFFECT_RECIPE_INDEX.json`
- `C:/Users/sang.tran/.codex/skills/vfx-reference-art-qc/knowledge/verified-techniques.json`
- `E:/VFXForge-Suite/playbook/02. VFX Field Guide & Masterclass/Field Guide/01. Foundations/31. Divergence và Curl ở Mức Trực Quan.md`
- `E:/VFXForge-Suite/playbook/02. VFX Field Guide & Masterclass/Field Guide/06. Applied Concepts/77. Flow Mapping và Advection Texture - Giả Lập Dòng Chảy Nước và Dung Nham.md`
- `E:/VFXForge-Suite/playbook/02. VFX Field Guide & Masterclass/Field Guide/04. Renderer Contract/12. DepthFade và Soft Particles.md`
- `E:/VFXForge-Suite/playbook/02. VFX Field Guide & Masterclass/Field Guide/09. Agent Recipes/09. Build Gameplay Trail Ribbon VFX.md`

No material, texture, flipbook, or mesh is being assigned in this planning step. The resource evaluation gate will run before any renderer resource swap.
