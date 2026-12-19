# Serenity Organic Granular Fluid Continuum - Product Completion Goal

## North-star goal

Deliver a commercially presentable Serenity Organic Granular Fluid Continuum product for Unreal Engine 5.9, using only runtime Niagara and NiagaraFluids dependencies, with a reproducible evidence trail from source review through final Gumroad packaging.

The finished product must behave as a continuous 3D granular material, show broad Suminagashi folds with readable mineral structure, preserve the runtime contracts, meet the performance budget, and ship with clean reusable assets and documentation.

## Workstreams

### 1. Repository and knowledge integrity

- Keep the repository on the intended reviewed baseline.
- Maintain the VFXForge Knowledge index and approved visual-analysis receipt.
- Keep all project paths repository-relative in scripts.
- Keep VFXForge editor-only and preserve stock Niagara/NiagaraFluids runtime dependencies.

### 2. Physical simulation integrity

- Preserve the two-emitter architecture and all seven Scratch Pad HLSL modules.
- Maintain continuous E1 FLIP/PBD bed coverage and volumetric E2 mantle/buttress structure.
- Avoid closed-box linear wind, particle drainage, non-positive Jacobians, oversized grains, black tunnels, detached polka-dot fade, and unstable seams.
- Verify each physical claim with SimCache or deterministic capture evidence.

### 3. Reference-driven art direction

- Match the reference movement and broad 2-3-wave S-fold silhouette.
- Keep the material readable at 1:1 pixels in straight-on, three-quarter, side, and tip-close views.
- Evaluate silhouette, color continuity, grain scale, crest dissolve, side-volume fill, and edge safety independently of technical pass results.

### 4. Runtime and performance

- Preserve LiveSwap with zero simulation resets.
- Preserve exact pure-black output.
- Validate all exposed User parameters, including 3:4 simulation bounds.
- Run two real Standalone 1920x1080 NoVSync 60-second benchmarks with mean FPS >= 60 and zero frames over 50 ms.

### 5. Verification and release

- Execute Stage 1, Cold 1:1 Art QC, and Stage 2 in that order.
- Generate the complete video and CSV evidence set only after the preceding gate passes.
- Create clean commercial copies under `/Game/VFX/SerenityFlow/`.
- Export the seven final HLSL files, parameter manifest, benchmark CSVs, videos, reports, and a release checklist.

## Operating rule

This goal is intentionally slow and evidence-led. Every iteration must include a hypothesis, a bounded change, compile/lint results, SimCache metrics, visual proof, and a decision to keep or revert. Technical compilation alone never advances the gate. No Stage 2 work begins while Stage 1 or Cold QC is blocked.

## Current known blockers

- Stage 1 seam mismatch remains above threshold.
- SimCache cavitation remains high.
- Sprite overlap triggers an aperture-trap warning.
- Optical-flow result is above the target ceiling in the active capture.
- Art evidence exists but still shows an overbuilt mound silhouette.

## First action for this goal

Perform a complete baseline audit and write a dated evidence report before the next physical edit. The audit must record compile health, runtime contracts, SimCache seam/cavitation/aperture metrics, active deterministic capture metrics, current User parameters, and Git state.
