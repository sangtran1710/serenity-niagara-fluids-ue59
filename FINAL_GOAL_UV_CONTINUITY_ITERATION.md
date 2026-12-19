# FINAL GOAL UV Continuity Iteration

Changed E2 spawn UV from the warped color UV to a shared world-normalized UV derived from `p_xy` and the simulation extents.

Measured result

- Compile healthy with zero compile errors.
- Seam P90 DeltaE2000 improved from `21.050` to `20.710`.
- Occupancy empty fraction improved from `44.458%` to `44.287%`.
- SimCache remains fail, so Stage 1 is still open.

Decision

Keep this change because both seam and occupancy moved in the correct direction. Continue with bounded UV continuity work before moving to later gates.
