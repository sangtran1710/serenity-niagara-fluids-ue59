# P25N Swirl Field Constant Test

## Hypothesis
The live-tested HOME_REVIEW_RESPONSE constants `18.40 / 3.80` at `76 / 46 cm` might improve the transport and reduce seam/cavitation relative to the current `17.80 / 5.20` field.

## Measurements

- `18.40 / 3.80`: seam P90 `15.461`, empty occupancy `44.104%`, holes `96`, flow `74.654 px/s`
- Restored `17.80 / 5.20`: seam P90 `15.272`, empty occupancy `44.189%`, holes `88`, flow `78.286 px/s`

The live-tested constants regressed seam, cavitation and flow in this current asset state, so they were reverted. The original field remains selected. Both compile and runtime contracts stayed healthy.
