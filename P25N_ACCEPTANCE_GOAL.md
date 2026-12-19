# Serenity P25N Acceptance Goal

## Single goal

Bring Serenity Organic Granular Fluid Continuum to a reproducible commercial-acceptance state in Unreal Engine 5.9.

Acceptance requires all three gates to pass in order.

1. Stage 1 technical and physics gates
2. Cold 1:1 Art QC with no axis at 2/4 or below
3. Stage 2 runtime benchmarks, clean videos, comparison video, and commercial asset copies

## Autonomous execution contract

The work follows a repeatable repair loop without waiting for manual reminders.

1. Inspect the latest evidence and identify the highest-impact failing gate.
2. Make the smallest justified Niagara/HLSL or presentation repair while preserving runtime contracts and exposed User parameters.
3. Compile and validate physics lint, Jacobian safety, SimCache, deterministic capture, and runtime contracts.
4. Re-run the current gate until its evidence passes.
5. Advance only after the previous gate passes.
6. Record every decision, metric, artifact, and remaining failure in markdown and Git history.

## Hard acceptance targets

- Stage 1 optical flow 8.5-16.5 px per 0.25 s
- Side-view black void <= 3.5%
- E1 sprite ratio <= 1.25 and bedCover <= 1.16
- Seam DeltaE2000 <= 3.8 target
- Jacobian folding 0.00% for geometric and color warp
- No oversized background grains
- Pure-black output max RGB 0.0
- LiveSwap simulation resets 0
- Two standalone 1920x1080 60-second CSV benchmarks, mean FPS >= 60, zero frames over 50 ms
- Four clean 1080p60 videos and one text-free reference comparison video
- Commercial assets copied under `/Game/VFX/SerenityFlow/`

## Current checkpoint

P25N HLSL is applied and compiles. Runtime contracts pass. Active capture is visible and edge-clean. Stage 1 remains blocked by optical overshoot, cavitation, seam mismatch, and unresolved visual shape quality.
