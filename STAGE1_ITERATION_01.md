# Stage 1 Completion Goal - Iteration 01

Hypothesis tested

Lowering the E2 velocity relaxation from `7.8` to `5.0` would reduce the visible optical-flow overshoot.

Result

- Niagara compile remained healthy.
- Active capture stayed edge-clean.
- Median optical speed worsened from the prior ~`74.7 px/s` to `79.97 px/s`.

Decision

Reverted the relaxation change. The Stage 1 goal remains open. The next iteration will target the actual camera-projected flow source and will not use relaxation alone as a proxy for screen motion.
