# Stage 1 Camera Candidate Evaluation

FOV 80 candidate results

- Median optical flow `62.54 px/s`, within the Stage 1 band.
- Four-edge clean `true`.
- Capture visible and resident.
- Native frame inspection shows the formation occupies only a small central portion of the 1920x1080 frame. This candidate improves the numeric flow gate by shrinking projection, but it is not yet an acceptable art framing.

Decision

Do not declare Stage 1 pass. Camera correction must preserve readable framing while keeping optical flow in range. The next iteration will solve framing and flow together instead of accepting a numerically passing but visually undersized composition.
