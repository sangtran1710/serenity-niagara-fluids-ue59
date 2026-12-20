# Executor B Independent Validation Rubric — Dense Ground Carrier and Hero Curl

Date: 2026-12-20
Scope: read-only validation of future Executor A scratch assets for the active Stage Goal. No master edits, commits, or pushes.

## Reference lock

Use only these true targets:

- `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`
- `References/Ref_Annotated_Deneme.jpg`
- `References/ArtDirection_Notes_Dec07/03_Deneme_Extra_452AM.png`
- `References/ArtDirection_Notes_Dec09/01_Deneme_Dec09_244AM.png`
- `References/ArtDirection_Notes_Dec17/01_Deneme_Dec17.png`
- `References/ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg`
- AI SAMPLE panels only in `References/ArtDirection_Notes_Dec19/Deneme.png` and `Deneme_13.png`

Rejected clips, defect screenshots, old UE WIPs, `IMG_4662.mov`, the right half of `Deneme.mp4`, and fast-fade bug recordings are excluded as targets.

## Gates

### A. Neutral-grey silhouette gate

Capture front, side, three-quarter, 3:4 and 1:1 against neutral grey. Pass requires one continuous bed-to-fold medium, a dense ground carrier, a filled hero curl cross-section, coherent inner eye/crevice, tapered camera-ward tip, companion and micro formations, and no visible slab, wire strand, detached droplet field, blunt bulb, or empty black particle holes.

### B. Color/material gate

Color review follows silhouette review. Pass requires matte-to-satin granular response, readable individual grains, layered green/cyan/yellow/orange/red/white color separation, deep crevice self-shadow, restrained emission, and consistent grain spacing across bed and curls. Reject bright luminous slabs, flat unlit white cards, or airborne-incompatible texture/material assignments.

### C. Composition gate

3:4 is primary. The bed must occupy the frame with folds emerging from it. 1:1 must use the same system and remain coherent. Edge cleanliness is necessary but insufficient. Sparse central formations with large unused black margins fail product viability.

### D. Motion and fade gate

Use at least a 1-second capture for technical motion and a longer window when available. Verify shared-field advection, depth-axis hero motion, companion/micro coexistence, calm surface zones, smooth tip hold and return, and a materially slow fade from tip and outer edge inward. No mechanical emitter choreography, pop-off, or sudden reversal.

### E. Compile and stack gate

Require `compile_healthy=true`, `outstanding_compilation=false`, zero errors, zero warnings, zero dependency errors, and no null Simulation Stage Scripts or private-object reference diagnostics in the relevant scratch logs.

### F. SimCache density gate

Require no interior cavitation holes, no tearing, no single-valued heightfield-collapse warning, and no large hollow gaps. Record alive particles, occupancy, hole bins, hollow gap, overhang ratio, and seam metrics. Sprite-size increases alone do not satisfy this gate.

### G. Runtime contract gate

Verify User controls for scale, tip pull, density, color texture and fade duration. Test live color-texture swap with zero simulation reset and pure-black texture with strict `max_rgb == 0.0`. Record untested subcontracts explicitly.

### H. Performance gate

Require a fresh standalone 1080p 3:4 CSV for 60 seconds, mean FPS at least 60, and zero hitches over 50 ms. Short captures cannot substitute for this gate.

## Decision rule

A scratch asset is mergeable only when all technical gates pass and direct visual review against the locked true targets passes. Edge-clean capture, compile health, or motion metrics alone do not establish visual success.
