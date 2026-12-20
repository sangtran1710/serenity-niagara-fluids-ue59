# Stage 1 Current Snapshot

Authoritative snapshot after restoring the selected P25N state and auditing the Niagara Grid3D warnings.

- Runtime contracts: pass
- Physics lint: `0 errors / 0 warnings`
- SimCache pass: fail
- Seam P90: `13.573` DeltaE2000
- Empty occupancy: `44.031%`
- Cavitation holes: `94`
- Optical flow: `81.364 px/s` in the current short capture
- Coverage: `11.915%`

The 24 Niagara stack warnings are native Grid3D validation warnings on resample-disabled `GridToSampleTo` inputs. The 13-stage FLIP pipeline and actual grid bindings are present. No engine-owned grid metadata was changed.

Cold QC and Stage 2 remain gated until the SimCache seam and cavitation requirements pass.
