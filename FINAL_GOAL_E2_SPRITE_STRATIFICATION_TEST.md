# E2 Sprite Stratification Test

## Hypothesis
The SimCache diagnostic reported `sprite_overlap_ratio = 4.81` and recommended smaller crisp top-surface sprites. E2 `OutSpriteSize` was reduced from multiplier `0.82` to `0.60`, while E1, motion and UV fields stayed unchanged.

## Measurements

- E2 multiplier `0.60`: seam P90 `14.256`, empty occupancy `44.250%`, holes `83`, optical flow `80.996 px/s`, coverage `11.900%`
- Restored multiplier `0.82`: selected because the candidate did not improve seam or occupancy and only changed a noisy short-flow measurement.

The candidate was reverted. Compile and runtime contracts remained healthy.
