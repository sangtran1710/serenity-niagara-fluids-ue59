# Root Sync Collar Structural Test

## Hypothesis
Widening the E1 color-UV synchronization collar from 8.5 cm to 12 cm could reduce the E1/E2 seam by giving the ground pigment more time to converge toward the shared world-normalized UV field.

## Result

- 12 cm collar: seam P90 14.865, empty occupancy 44.238%, cavitation holes 88
- Restored 8.5 cm collar: seam P90 14.251, empty occupancy 44.116%, cavitation holes 88

The wider collar worsened seam and occupancy, so it was reverted. The restored 8.5 cm collar remains selected and the Niagara system was recompiled and saved.

Physics lint stayed at 0 errors / 0 warnings. Runtime contracts stayed passing. Stage 1 remains open.
