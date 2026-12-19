# Stage 1 Completion Goal

## Definition of done

Stage 1 is complete only when the P25N system passes every fast gate with saved evidence.

- Optical flow is within `8.5-16.5 px / 0.25 s`.
- Side-view black void is `<= 3.5%`.
- E1 sprite ratio is `<= 1.25` and `bedCover <= 1.16`.
- Seam P90 DeltaE2000 is within the Stage 1 threshold.
- `G_C2 <= 3.5%` and `Gap <= 1.15%`.
- Geometric and color warp Jacobian folding are both `0.00%`.
- Fade duration is within `1.75-2.35 s`.
- Straight-on deterministic capture is visible and has zero edge clipping.
- Physics lint reports `0 errors / 0 warnings`.

## Execution rule

Work only on the highest-impact failing Stage 1 gate. Each iteration must have one bounded hypothesis, one controlled change, compile and lint evidence, SimCache evidence, deterministic capture evidence, and a keep/revert decision. No later-stage work begins until this goal passes.

## Current blockers

The current baseline fails optical flow, seam continuity, occupancy/cavitation, and aperture-trap checks. The last reliable active capture measured approximately `74 px/s`, above the Stage 1 ceiling.
