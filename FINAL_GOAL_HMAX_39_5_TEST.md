# E1 H-target Ceiling Test

## Hypothesis
Raise the E1 `H_target` clamp from `34.5 cm` to `39.5 cm` under active wave roots, matching the documented ceiling recommendation, to reduce side-view voids and cavitation.

## Measurements

- `H_target max 39.5 cm`: seam P90 `14.877`, empty occupancy `45.129%`, holes `91`, flow `80.235 px/s`
- Restored `H_target max 34.5 cm`: seam P90 `13.726`, empty occupancy `44.116%`, holes `81`, flow `77.602 px/s`

The 39.5 cm ceiling worsened seam, occupancy and cavitation, so it was reverted. The 34.5 cm state remains selected. Compile and runtime contracts stayed healthy.
