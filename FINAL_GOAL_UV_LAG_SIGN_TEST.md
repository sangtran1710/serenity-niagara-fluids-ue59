# UV Lag Sign Test

## Hypothesis
The SimCache diagnostic suggested an analytical UV lag. Since positive lag worsened the seam, the opposite sign was tested while keeping geometry and physical velocity unchanged.

## Measurements

- `tau_lag = -0.10s`: seam P90 `13.334`, empty occupancy `44.202%`, holes `93`, flow `78.511 px/s`
- `tau_lag = -0.20s`: seam P90 `15.138`, empty occupancy `44.238%`, holes `91`, flow `76.106 px/s`
- Restored no-lag state: selected. Runtime contracts pass with LiveSwap reset `0` and pure-black max RGB `0`.

The small negative lag improved seam slightly in one short probe but worsened occupancy and holes, and the larger negative lag regressed all metrics. It was reverted because it does not produce a Stage 1 pass or stable multi-metric improvement.
