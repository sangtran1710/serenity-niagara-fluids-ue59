# Stage 1 Optical Flow Goal - Iteration 02 Result

Hypothesis

Scaling the E2 target velocity by `0.80` would lower screen-space optical flow.

Result

- Compile stayed healthy.
- Active capture stayed edge-clean.
- Median optical speed was `76.35 px/s`, worse than the previous `74.73 px/s`.

Decision

Reverted the change. The Stage 1 goal remains open. This confirms that the visible flow is not controlled monotonically by this E2 velocity scale alone.
