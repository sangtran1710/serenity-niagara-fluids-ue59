# E2 Under-Buttress Fraction Follow-up

## Hypothesis
The 50% under-buttress fraction may be overfilling the FLIP overlap region. Lower fractions were tested while preserving total SpawnRate and velocity fields.

## Measurements

- `42%`: seam P90 `13.180`, empty occupancy `44.177%`, holes `94`, flow `76.066 px/s`
- `46%`: seam P90 `13.754`, empty occupancy `44.238%`, holes `89`, flow `78.171 px/s`
- Restored `50%`: selected. Runtime contracts pass with LiveSwap reset `0` and pure-black max RGB `0`.

Neither lower fraction satisfied Stage 1. The 42% candidate had the lowest seam in this short audit but materially worse cavitation. The 46% candidate was also worse than the selected state on occupancy and holes.
