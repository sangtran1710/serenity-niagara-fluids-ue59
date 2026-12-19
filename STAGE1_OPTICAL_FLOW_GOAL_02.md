# Stage 1 Optical Flow Goal - Iteration 02

Bring the active deterministic capture median optical speed into `34-66 px/s`, equivalent to `8.5-16.5 px per 0.25 s`, while keeping compile healthy, runtime contracts passing, and the existing E1/E2 architecture unchanged.

Bounded hypothesis

The E2 update target velocity is producing excess screen-space displacement. Apply one `0.80` scale to the target velocity before relaxation. Keep all other physics and color logic unchanged.

Pass or revert

Keep the change only if the capture moves toward the Stage 1 band without a new compile or runtime failure.
