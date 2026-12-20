# P27 implementation handoff

P26v3 is rejected as a 2D strip topology. The next live experiment is P27, a scratch-only lifted emitter driven by a 3D centerline and a true disk cross-section.

## Current blocker

The checked-out project is launching with UE 5.8 while the VFXForge plugin declares UE 5.9. The Forge MCP endpoints on ports 19090 and 19091 are unavailable. No live Niagara asset was changed by this handoff.

## Implementation payload

- `Codex_UE59_Harness/p27_centerline_volume_hlsl.py`
- `P27_CENTERLINE_UPDATE_HLSL` stores a camera-ward centerline in `z`, builds a finite-difference frame, applies `CrossX/CrossY` as a disk cross-section, bridges roots to `FloorZ`, tapers toward the tip, and delays kill until the end of life.
- `P27_3X4_DEFAULTS` sets the default composition to 3:4 while retaining runtime parameters.

## Required live sequence

1. Start the project with UE 5.9 and establish the Forge MCP session.
2. Create a fresh approved Niagara analysis and a scratch clone. Keep `save_asset=false`.
3. Add spawn attributes `PlumeId`, `ArcU`, `CrossX`, and `CrossY`.
4. Apply the P27 update module to the lifted emitter only. Keep the existing ground emitter separate.
5. Inspect material suitability and renderer hygiene before assignment.
6. Capture isolated neutral-grey front, side, 3:4, and 31-frame motion sequences.
7. Reject if the 1:1 frame still reads as a sheet, has internal holes, or lacks a pulled tip.
8. Run SimCache, runtime contracts, and a 300-frame standalone 1080p benchmark.

This file is a payload and design handoff. It is not a visual pass or a release asset.
