# FINAL GOAL PBD Radius Iteration

Tested `User.PBDCollisionRadius` around the selected default.

- `0.50`: seam `15.518`, empty `44.153%`, holes `90`
- `0.55`: seam `14.860`, empty `44.238%`, holes `86`
- `0.60`: seam `15.564`, empty `44.104%`, holes `85`
- Additional noisy repeats at `0.59` ranged `13.712-14.608` seam and did not produce stable occupancy improvement.

Restored and saved `0.55`. Runtime contracts remain passing. No Stage 1 pass is claimed.
