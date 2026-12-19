# Stage 1 Camera Projection Diagnostic

Using the restored P25N simulation with no physics mutation:

- Baseline FOV 60 degrees measured `74.73 px/s`.
- FOV 68 degrees measured `72.09 px/s`.
- FOV 78 degrees measured `62.15 px/s`, which is inside the Stage 1 flow band.
- Moving the camera farther to X=-560 at FOV 60 measured `73.69 px/s`.

The result isolates a projection/FOV effect rather than a monotonic simulation-velocity effect. FOV 78 is a candidate camera correction, pending framing and Cold QC. No Stage 1 pass is claimed until the corrected camera is checked for silhouette scale, edge safety, and side-view coverage.
