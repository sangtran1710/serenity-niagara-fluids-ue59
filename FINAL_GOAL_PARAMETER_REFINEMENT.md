# FINAL GOAL Parameter Refinement Iteration

Local sweeps around the selected parameters produced:

- `GroundDepthWave=1.15` remained the best depth result in the tested neighborhood.
- `ColorMode=1.72` produced seam P90 `13.498`, better than `1.71` (`15.090`), `1.73` (`14.661`), and the prior `1.75` (`14.668`).
- Occupancy at the best run was approximately `44.25%` empty.
- `ColorMode=1.72` was saved after the sweep.
- Runtime contracts remained passing after save.

Stage 1 is still open because seam and occupancy remain above their gates.
