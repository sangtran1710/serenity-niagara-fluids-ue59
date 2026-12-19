# Stage 1 Continuous Run - E1 Motion Test

Reduced E1 velocity-gain input from `13.5` to `8.5` in a bounded test.

Result

- Compile healthy.
- Capture edge-clean.
- Optical flow worsened to `77.72 px/s`.

Reverted immediately. E1 gain alone does not monotonically control the camera-space flow metric.
