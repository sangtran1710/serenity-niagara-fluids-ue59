# Serenity UE5.9 Anti-Review Status — H4 Scratch Evidence

Date: 2026-12-20  
Branch: `ue59-handoff`

## Scope

This report records the current H4 scratch candidate for the reset objective in `02_PROJECT_RESET_SITUATION_AND_GOALS.md`. It is an evidence handoff, not a completion claim.

## What was verified

- H4 scratch system: `/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField`
- Two emitters are owned and compile successfully.
- `AddVelocity` was disabled at Particle Spawn for both emitters under the approved analysis ID.
- Latest compile diagnostics report zero errors and zero warnings.
- Latest stack validation reports zero issues.
- Material suitability was checked before use. The accepted material is used only on SpriteRenderer.
- Deterministic captures were produced at 1920x1080, side view, and 1080x1440 vertical 3:4.
- Master assets were not modified. All H4 edits used `save_asset=false`.

## Current evidence

- Refined capture report  
  [`Deliverables/H4_CPU_CurlField_Refined/H4_CPU_CurlField_Refined_Report.json`](Deliverables/H4_CPU_CurlField_Refined/H4_CPU_CurlField_Refined_Report.json)
- Front 1:1 frame  
  [`Deliverables/H4_CPU_CurlField_Refined/front/frame_0015.png`](Deliverables/H4_CPU_CurlField_Refined/front/frame_0015.png)
- Side frame  
  [`Deliverables/H4_CPU_CurlField_Refined/side/frame_0015.png`](Deliverables/H4_CPU_CurlField_Refined/side/frame_0015.png)
- 3:4 frame  
  [`Deliverables/H4_CPU_CurlField_Refined/vertical_3x4/frame_0015.png`](Deliverables/H4_CPU_CurlField_Refined/vertical_3x4/frame_0015.png)
- Compile diagnostics  
  [`h4_get_niagara_compile_diagnostics.json`](h4_get_niagara_compile_diagnostics.json)
- Stack issues  
  [`h4_get_niagara_stack_issues.json`](h4_get_niagara_stack_issues.json)

## Anti-review verdict

**FAIL — do not merge as a commercial asset.**

Direct 1:1 inspection still shows detached ribbon-like strips, gaps inside curl formations, weak ground-to-curl continuity, and no convincing distinct tips pulled toward the camera. The visual result remains visibly different from the target references.

The candidate also does not yet prove the full product gate. SimCache evidence still reports low XY occupancy, cavitation, seam color mismatch, mechanical periodicity, and insufficient visible motion. No 60-second standalone 1080p benchmark has passed. Fade behavior, texture-driven color swapping, and final runtime contracts remain unverified for a release candidate.

## Decision

This commit is an honest anti-review handoff of the current failed candidate and its evidence. It does not claim SUCCESS, does not promote H4 into `/Game/VFX/SerenityFlow/`, and does not include a push of unverified scratch scripts or transient assets.

## Next required work

1. Replace the bead/ribbon topology with a genuinely continuous 3D medium.
2. Add explicit camera-ward tip geometry with scale hierarchy.
3. Re-run 1:1, side, 3:4, motion, fade, SimCache, runtime-contract, and 60 FPS checks.
4. Commit only after every requested gate passes.
