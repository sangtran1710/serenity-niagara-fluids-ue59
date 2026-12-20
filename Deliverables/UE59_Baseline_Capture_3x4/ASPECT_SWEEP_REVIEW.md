# Runtime aspect sweep review

The Forge v1.3 parameter sweep tested runtime overrides without recompiling or dirtying the package.

- `V01_3x4`: `User.BoxHalfExtentX=90`, `User.BoxHalfExtentY=120`
- `V02_1x1`: `User.BoxHalfExtentX=120`, `User.BoxHalfExtentY=120`

Both variants passed the sweep's technical constraints and had clean four-edge borders. Optical flow measured 14.82 px/s for the 3:4 variant and 16.05 px/s for the 1:1 variant.

Direct contact-sheet review shows both variants remain the same broad, flat sheet. The 3:4 override changes the slab proportions but does not create clear lifted curls, camera-ward tips, 3D depth separation, or a natural ground-to-curl continuum.

## Decision
Framing controls are functioning at runtime. The dominant failure is topology and representation, so further scalar-only tuning is rejected. The next implementation step must change the lifted representation while preserving the working runtime aspect controls.
