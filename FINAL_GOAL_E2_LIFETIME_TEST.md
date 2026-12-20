# E2 Lifetime Density Test

## Hypothesis
Increase E2 lifetime by `20%` to raise resident particle density without increasing SpawnRate.

## Measurements

- Lifetime `1.20x`: seam P90 `14.490`, empty occupancy `42.175%`, holes `99`, coverage `12.220%`, flow `77.055 px/s`
- Restored lifetime: runtime contracts pass with LiveSwap reset `0` and pure-black max RGB `0`

The longer lifetime improved empty occupancy and coverage but increased cavitation and seam. It was reverted because the Stage 1 physical gate is stricter than coverage alone.
