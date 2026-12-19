# Product Completion Repair Iteration 02

Hypothesis was that oversized sprites were causing aperture-trap behavior and suppressing visible motion.

Change applied

- E1 and E2 particle sprite output was scaled to `0.82x` while preserving `User.GrainSize` and particle counts.
- All seven HLSL modules passed local physics lint.
- Niagara compile remained healthy with zero compile errors.

Measured result

- SimCache still failed overall.
- Seam P90 DeltaE2000 `21.403`.
- Occupancy empty fraction `44.324%`.
- Sprite overlap ratio improved from the previous `5.878` to `4.821`.
- Isolated SimCache optical-flow measurement remained `0`.

Decision

Keep this bounded sprite-size change as a partial improvement. The next repair must address volume occupancy and seam structure. No Stage 1 pass is claimed.
