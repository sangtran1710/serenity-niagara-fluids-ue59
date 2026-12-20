# Dance of Serenity Target Analysis

Date: 2026-12-20
Target commit: a851922
Primary reference: `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`

## Reference lock

This analysis uses only the clean artwork crop, the reference map, the annotated Dance of Serenity stills, the 4K granular cloth reference, and the `AI SAMPLE` panels. `IMG_4662.mov`, the Dec08 UE WIP, the Dec19 fast-fade bug clip, the right half of `Deneme.mp4`, and defect screenshots are negative references.

The master video is 1168×1168 at 60 FPS, 1010 frames and 16.83 seconds. The visual field stays densely occupied. A coarse sample across 12 frames measured saturated-color coverage of 0.758–0.876 inside a central 92% ROI. This is a descriptive signal for composition density, not an acceptance metric by itself.

## Visual art analysis

### Macro composition

- The artwork reads as one continuous mineral/granular bed filling most of the frame.
- Raised folds emerge from the bed without a visible seam or separate emitter boundary.
- Several formations coexist. One or two large folds establish the composition while smaller curls and calm thin surface bands provide scale contrast.
- Negative space is mostly deep crevice shadow inside the material, not empty black gaps between particles.

### Meso formation anatomy

- A curl is a thick sculpted sheet or tube with a coherent outer silhouette, an inner eye/crevice, and a tapered pulled tip.
- The tip is slender and extended. It curves in an S-like path and projects toward the camera along depth.
- Large and small formations use the same grain language, but their radius, turn length and tip reach differ clearly.
- Ground motion is subtle and broad. It supports the lifted folds instead of becoming a separate flat plane.

### Micro surface and color

- Grains are individually readable and packed with near-uniform spacing.
- Interior curl pockets do not expose isolated dots or holes. Dark regions are occlusion and crevice shadow.
- Color is layered across the surface with greens, blue/cyan, yellow, orange, red and white. Contrast follows ridges, folds and depth.
- The material is matte-to-satin granular. It has self-shadowing and depth cues. It does not read as emissive white sprites.

### Forbidden visual outcomes

- White luminous slab
- Wire-like airborne strands
- Detached droplets inside curl pockets
- Flat sheet or checkerboard/skybox presentation
- Blunt bulb returning to ground
- Uniform single-scale formation
- Black gaps that are caused by missing particles rather than crevice shadow

## Motion analysis

- Motion is a continuous advection of a surface field. The bed remains present while folds travel and roll.
- Large curls move along the depth axis toward the viewer. Their silhouette changes through roll-up, stretch and partial return.
- Smaller curls coexist beside the hero fold and appear as local disturbances from the same bed.
- Tips pull outward, hold their form briefly, then break away through a long, smooth dissipation. They do not pop into a few dots.
- The surface has calm zones with low curl amplitude. This contrast makes the active formations readable.
- There is no mechanical emitter-by-emitter motion. All layers share one velocity field and one material density logic.

## Timing model

Use a normalized 0–1 lifetime for each ridge element.

1. Birth 0.00–0.12. Density ramps in while the root remains attached to the bed.
2. Lift 0.12–0.42. Curvature and depth pull increase smoothly. Cross-section stays filled.
3. Sculpt 0.42–0.72. Tip reaches maximum camera-ward extension. Hero and companion formations have distinct radii.
4. Return/roll 0.72–0.88. The fold relaxes into the shared field. Avoid sudden velocity reversal.
5. Fade 0.88–1.00. Reduce alpha and local density continuously. Preserve the silhouette through most of this window and dissolve from the tip and outer edge inward.

The final fade window must be materially slower and smoother than the rejected Dec19 bug clip.

## Technical translation for UE 5.9 Niagara

### Simulation architecture

- Use one shared 3D field for ground and curl layers. The ground bed is a persistent dense carrier, not a separate decorative plane.
- Use GPU Simulation Stage or Grid3D/FLIP-compatible field sampling for advection and cohesion. Stage order should be field sample, tangent/depth pull, divergence-free advection, cohesion/deposit, then lifetime/fade.
- Represent each formation by a centerline plus a real cross-section or volume occupancy. A centerline-only sprite ribbon is insufficient.
- Use three formation families with explicit scale bands, for example hero, companion and micro. They must share field coordinates but have different radius, arc length and tip reach.
- Add a tip carrier that projects along camera-forward depth while retaining tangent alignment. Clamp the depth pull and use critically damped integration.
- Use a density/cohesion pass or volume occupancy test to prevent interior holes. Do not repair holes by simply increasing sprite size.

### Rendering and material

- Use a non-emissive or restrained lit granular material with albedo/color layering, roughness and self-shadowing.
- Inspect the chosen material and textures before assigning them. Reject flat-bottomed or airborne-incompatible textures.
- Keep grain spacing consistent across bed and folds. Do not use a flat unlit white particle card.
- Preserve pure-black border pixels in the framing layer. Do not let the floor or simulation touch the border.

### Runtime contracts

- Expose flexible `User.*` controls for formation scale, tip pull, density, color texture and fade duration. Do not hardcode one resolution.
- Primary capture is 3:4. A 1:1 variant must use the same system and controls.
- `User.ColorTexture` live swap must cause zero simulation reset.
- A pure black color texture must yield strict `max_rgb == 0.0`.
- Runtime must use stock UE 5.9 Niagara/NiagaraFluids. VFXForge is editor-only.
- Final standalone benchmark must be 1080p, 3:4, mean FPS ≥60 and zero hitches over 50 ms.

## Build sequence

1. Lock ground carrier and dense occupancy before authoring tips.
2. Prove one hero curl with filled cross-section in neutral grey.
3. Add companion and micro families using the shared field.
4. Add camera-ward tip carrier and slow fade.
5. Apply material/color layering after silhouette and density pass.
6. Capture front, side, three-quarter, 3:4 and 1:1 against the locked references.
7. Run SimCache, runtime contracts and 60-second performance.
8. Build clean side-by-side deliverables with no text banners.

## Current project diagnosis

The existing P25N/H4 scratch candidates fail at the architecture level. They show centerlines, slabs or sparse airborne strands. They do not yet provide the dense continuous granular volume, deep crevice shadow, color layering or long fade behavior required by this reference. Further scalar tuning of those candidates is not a valid path to visual acceptance.
