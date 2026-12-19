# Niagara Fluids Grid3D FLIP & Scratch Pad HLSL Physics Contracts (UE 5.8 - 5.9)

## 1. Divergence-Free Closed-Box Advection & Grid3D FLIP Column Compatibility
- In a closed granular/fluid tank (`Grid3D_FLIP_FluidControl_Emitter`), every tick executes `Rasterize Particles -> Compute Divergence -> Solve Pressure -> Project Pressure`.
- **Anti-Pattern (Uniform Linear Wind & Convergent Sinks):** Adding a uniform horizontal translation vector (`+v_wind`) or strong convergent horizontal sink (`div(v_xy) < 0`) drains upwind walls and evacuates `4 cm` spatial floor bins.
- **Anti-Pattern (Vertical Shear Against FLIP Grid):** Pinning a basal sub-layer to `0.0 cm/s` while driving upper layers at `> 22 cm/s` introduces sharp vertical shear across FLIP grid cells, causing pressure projection to cavitate `15-40` floor bins.
- **Verified Technique (`TECH_NIAGARA_HLSL_0012`):** Drive horizontal tank transport via strictly divergence-free 2D curl (`CURL2_SIMPLEX`: `float2(dPsi/dy, -dPsi/dx)`, `div == 0`) applied uniformly across the vertical FLIP column (`w_feed_z = 0.0`) with smooth C1 two-way wall tapering (`smoothstep`) and `tanh` speed soft-clipping (`<= 32.5-35.0 cm/s` at `76/46 cm` scales). Move macro wave formations via orbital + curl phase meandering of the ridge level-set field rather than draining tank mass.

## 2. Smooth Non-Folding Domain Warping (Jacobian Gate)
- Any 2D spatial or UV domain warp `q(x) = x - D(x, t)` must satisfy `det(I - J_D) > 0.10` (`0.00%` Jacobian folding) across the entire tank.
- High-frequency (`<= 36 cm`) or excessive-amplitude warps fold space (`det(J) <= 0`), shredding smooth Suminagashi bands into ragged cow-spot blotches and tearing level-set ridges (`|grad(Phi)| -> 0`).
- Separate broad Color Warp (`148 / 76 cm` + orbital meander) from smooth Geometric Warp (`132 / 68 cm`), and verify `0.00%` folding in NumPy before GPU compilation.

## 3. Breaking the UV Relaxation Aperture Trap
- If open-ground `k_relax` is too high (`>= 0.28/s`) or `root_sync` is too wide (`sigma >= 20 cm`), `UVIn` relaxes rapidly back to Eulerian `ev_uv(x, t)` so color bands appear frozen while grains slide underneath (Aperture Trap).
- Keep open-ground `k_relax` low (`~0.075 - 0.10/s`, `~10-13s` Lagrangian advection memory) and restrict rapid `root_sync` (`~6.4 - 8.8/s`) to a tight `sigma ~ 6.8 - 8.5 cm` collar hidden directly beneath the launching curtain root (`CIE dE2000 <= 4.0`).

## 4. Sub-Surface Grain Sizing & Pure Black Contract
- Never inflate sub-surface `bedCover > 1.16` (`max(E1.SpriteSize) / GrainSize <= 1.25`); oversized `2.5x` sub-grains poke through sloped 3D dunes as giant marbles.
- Gate all brightness normalization and minimum-luminance shadow floors by `pb_floor = smoothstep(0.0005, 0.0045, raw_luma)` so pure black `(0, 0, 0)` texture regions output strict `(0, 0, 0)` (`max_rgb == 0.0`).
