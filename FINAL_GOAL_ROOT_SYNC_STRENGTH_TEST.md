# Root Sync Strength Test

## Hypothesis
Increase the rapid root-sync strength from `6.40/s` to the Knowledge Base upper recommendation `8.80/s`, keeping the `8.5 cm` collar and `k_relax = 0.082/s` unchanged.

## Measurements

- `8.80/s`: seam P90 `14.702`, empty occupancy `44.324%`, holes `84`, flow `77.939 px/s`
- Restored `6.40/s`: selected because the stronger sync worsened seam and occupancy despite a small hole-count change.

The candidate was reverted. Compile and runtime contracts remained healthy.
