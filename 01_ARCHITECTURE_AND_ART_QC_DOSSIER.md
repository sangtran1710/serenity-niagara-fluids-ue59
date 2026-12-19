# Technical Architecture, UE 5.9 Notes & 25-Phase Art/Physics Dossier

## 1. UE 5.9 Niagara System & Level Topology

### Primary Writable Assets (`SerenityNiagaraFluids/Content/VFX/SonatFlow/Research/`)
1. **Niagara System:** `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster`
   - **Emitter 1 (`Grid3D_FLIP_FluidControl_Emitter` — Ground 3D Sand Continuum):**
     - `460,800` persistent live GPU particles inside a `240 × 240 cm` horizontal box (`User.BoxHalfExtentX = 120.0`, `User.BoxHalfExtentY = 120.0`, `User.FloorZ = 0.0`).
     - Runs stock `NiagaraFluids` 3D FLIP / PIC force stage + `PBD_IntraParticleCollision` (`User.PBDCollisionRadius = 0.55 cm` -> `1.10 cm` physical bead spacing) + 5 custom Scratch Pad HLSL modules:
       1. `SP_P4_InitGrainAndPBD` (`ParticleSpawn`, node `InitGrainAndPBD_HLSL`): initializes rectangular `(Hx, Hy)` scaled positions, `Particles.SpawnUV`, `PhaseLife`, `SpriteSize = GrainSize`, and `PBDCollisionRadius`.
       2. `SP_P4_SilkCurtainDynamics` (`ParticleUpdate`, node `SilkCurtainDynamics_HLSL`): computes volumetric 3D rolling dune height `H_target(x, y, t)`, per-particle vertical stratification `u_layer = pow(g_h3, 0.72)` with hydrostatic buoyancy (`-EffectiveGravityZ * g_mask`) so the entire 3D dune volume (`2.8 cm .. H_target`) stays solidly filled without bottom settling or hollow caves, plus incompressible 2D/3D curl swirl `ev_vg` and C1 two-way wall cushion.
       3. `SP_P4_ThinFoldAndHooks` (`SimulationStage[FLIP / PIC force]`, node `ThinFoldAndHooks_HLSL`): `dt`-invariant `pow(..., dt * 60.0)` two-way wall braking, vertical ceiling velocity cushion, and soft organic basal floor (`FloorZ + 2.40 cm`) feeding `PBD_IntraParticleCollision`.
       4. `SP_P4_CoherentPigmentAndTips` (`ParticleUpdate`, node `CoherentPigmentAndTips_HLSL`): advects/relaxes `Particles.SpawnUV` -> `SampleUV` (feeds `SampleTexture` on `User.ColorTexture`), computes stratified `SpriteSize` (**HARD RULE: `bedCover` MUST NOT exceed `1.16` anywhere!**), and subtle mineral UV micro-jitter.
       5. `SP_ApplyColorMode` (`ParticleUpdate`, node `ApplyColorMode_HLSL`): maps `SampledColor` (`ColorMode == 2.0`), 4-band diagnostic stripes (`1.0`), or neutral gray (`0.0`), applies black-protected brightness normalization (`pb_floor = smoothstep(0.0005, 0.0045, raw_luma)` -> exact `(0,0,0)` on pure black!) and PCG uint per-grain mineral sparkle (`User.MineralGrainContrast`).
     - Renderer: `SpriteRenderer` using `/Game/VFX/SonatFlow/Materials/MI_SonatFlow_LitGrainSprite` (Lit spherical-normal mineral bead sprite).

   - **Emitter 2 (`Serenity_CurlVeils` — 3D Sculptural Curl Formations):**
     - `~1,350,000 – 1,450,000` live GPU particles (`SpawnRate ~ 485,000 – 510,000 / s`, `Total_live = E1 + E2 ~ 1.85M – 1.95M` hitting `~63–66 FPS` Standalone `1080p`).
     - Runs 3 custom Scratch Pad HLSL modules + `SampleTexture`:
       1. `SP_CurlVeilSpawn` (`ParticleSpawn`, node `CurlVeilSpawn_HLSL`): 6-candidate 2-step Newton-Raphson importance sampler projecting random `(x, y)` candidates directly onto the level sets of the smooth scalar ridge potential `Phi(qa_geo, t) == phi_tgt`, inheriting exact `ev_Htarget`, `ev_uv`, and `ev_vg` from the 3D ground continuum (`Seam CIE ΔE2000 ~ 2.3–2.6`, invisible root transition!).
       2. `SP_CurlVeilUpdate` (`ParticleUpdate`, node `CurlVeilUpdate_HLSL`): pure smooth Eulerian 3D Curl advection (`CURL3_ANISO` + `CURL3_2POT` soft-clipped via `tanh`), Hero Spotlight height modulation (`1` larger Hero formation `~1.65–1.75x` vs compact companions), dynamic `(Hx, Hy)` perspective-compensated 4-edge cone cushion (`0/900` edge clips), and gradual `~1.85–2.20s` tip fade-out.
       3. `SP_CurlVeilApplyColor` (`ParticleUpdate`, node `CurlVeilApplyColor_HLSL`): identical shader to `SP_ApplyColorMode` so E1 and E2 share `1:1` mineral shading and pure-black `(0,0,0)` contract compliance.

2. **Studio Level & Cameras:** `/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25`
   - Hero Actor: `NS_SonatFlow_SerenityFinalMaster_Hero` at origin `(0, 0, 0)`.
   - `CineCameraActor` cameras (`16:9` `36.0 × 20.25 mm` sensor):
     - **Straight-On (`SO`):** top-down gallery framing (`box ROI` at `1920x1080` sits cleanly inside `x = 581..1337, y = 159..916` with generous black margins on all 4 edges).
     - **3/4 Oblique (`3Q`):** sculptural oblique gallery angle showing 3D wave height & dune relief.
     - **Side View (`CineCamera_SideView`):** `Location = (-395.0, 0.0, 56.0)`, `Rotation = (Pitch=-3.0, Yaw=0.0, Roll=0.0)`, `FocalLength = 50.0 mm` (horizontally frames the full `240 cm` bed + `110 cm` Hero spires).
   - Lighting:
     - `DirLight_RakingKey` (`cast_shadows = True`): `Intensity = 15.2`, `Rotation = (Pitch=-38.0, Yaw=6.0, Roll=0.0)`
     - `DirLight_FrontBellyFill` (`cast_shadows = False`): `Intensity = 2.85`, `Rotation = (Pitch=-62.0, Yaw=180.0, Roll=130.0)`
     - `SkyLight_GalleryBounce`: `Intensity = 2.65`

3. **Read-Only Validated Palettes (`/Game/VFX/SonatFlow/Research/`):**
   - `T_SonatFlow_SerenityMasterPalette_V16b` (primary production Suminagashi mineral palette: moss green, sage, celadon, creamy white, terracotta orange, cerulean blue)
   - `T_SonatFlow_SerenityMasterPalette_V16c` (high-entropy alternate palette)
   - `/Game/VFX/SonatFlow/Textures/T_SonatFlow_UVChecker` (for `LiveSwap` verification)

---

## 2. UE 5.9 Specifics & Fast Iteration Tricks

1. **25-Second Fast Compile Trick (CRITICAL!):**
   - If the level's `NiagaraActor` is actively ticking `1.85M` particles in the Editor viewport while you update 7 Scratch Pad HLSL modules, UE will re-warm the GPU simulation 7 times (`12–15 minutes` wasted!).
   - **Always detach `nc.set_asset(None)` before batch-editing Scratch Pad HLSL, then compile & reattach `nc.set_asset(sys_obj)` afterwards** — total compile + save drops to **`< 25 seconds`**! (Already implemented in `Codex_UE59_Harness/ue59_portable_common.py`).
2. **UE 5.9 Niagara Changes (`5.8 -> 5.9.0`):**
   - `UE 5.9` replaces `bUseMaterialCutoutTexture` on `UNiagaraSpriteRendererProperties` with `ENiagaraSpriteCutoutMode CutoutMode` (`None | Custom | Material | Texture`). On UE 5.9, `BoundingMode = BVC_EightVertices` + `CutoutMode = Custom` (or `Material`) trims quad corner overdraw cleanly with zero texture fetch overhead.
   - When modifying GPU `SimulationStage` stacks on UE 5.9, always wait synchronously (`WaitForCompilationComplete(true)`) before immediate `SimCache` or screenshot capture so async compute shaders don't race the capture.
   - **Backporting UE 5.9 -> UE 5.8:** Because UE 5.9 `.uasset` files carry UE 5.9 package version headers, always export your final 7 `.hlsl` files (`ground_init.hlsl`, `ground_dynamics.hlsl`, `ground_thin.hlsl`, `ground_pigment.hlsl`, `applycolor.hlsl`, `veil_spawn.hlsl`, `veil_update.hlsl`) + JSON parameter manifest to disk so the exact shaders can also be injected into a UE 5.8 `.uasset` in 30 seconds if the client remains on UE 5.8.

---

## 3. Hard-Won Physics Anti-Patterns From Phases 1–25 (DO NOT REPEAT!)

1. **NEVER Use Analytical Taco / Shark-Fin Sheet Formulas (`Phase 25L` Failure):**
   - Analytical normal-spring rails like `z = R * (1 - cos(theta))`, `s_target = R * sin(theta)` create stiff, mechanical plastic sails/shark-fins sliding over a flat floor. Keep E2 advection **100% pure smooth Eulerian 3D Curl + soft root launch**.
2. **NEVER Over-Warp Geometry or Color (`det(J) <= 0` Folding — `Phase 25f` & `25M` Failure):**
   - `CURL2_SIMPLEX` gradients have peak norm `~4.2`. Amplitude `9.0` at scale `76 cm` (`amp * 4.2 / 76 = 0.50`) folds `23%` of space (`det(I - J) <= 0`), shredding smooth Suminagashi bands into blotchy cow-spots. Always verify `det(J) > 0.10` (`0.00%` folding) in NumPy `< 2s`!
3. **NEVER Put Hard `if (zr < 18.0)` Branches Inside Velocity/Warp Fields (`Phase 25M Pass 10` Failure):**
   - A hard `if (zr < 18.0)` step discontinuity in `qa_geo` sheared a razor-straight diagonal tear right across the white curl canopy. Use `smoothstep(20.0, 48.0, zr)` C1 blends everywhere!
4. **NEVER Spawn E2 in Density-Starved Fringe Tails (`pow(spc, 1.85)` with `sp_gate = 0.06` — `Phase 25M Pass 9` Failure):**
   - Spawning at `3%` areal density in ridge tails while still launching vertically at `11 cm/s` shoots isolated orange sparks into empty black sky in `Side View`. Use a clean `sp_gate ~ 0.35–0.45` with a high uniform density floor `(0.60 + 0.40 * smoothstep(...))` and tangential end-taper `smoothstep(0.35, 0.58, spire)`.
5. **NEVER Add a Uniform Linear Wind Vector to Closed-Box E1 Ground (`NumPy Trap`):**
   - Adding uniform `+v_wind` to `E1` drains all `E1` particles off the upwind glass wall! Keep `E1` lateral velocity strictly divergence-free (`CURL2_SIMPLEX` streamfunction tapering smoothly at walls) while letting the *wave ridge potential* `Phi` and *marble phase* sweep across the box via orbital/vortex meandering + narrow `root_sync` (`sigma ~ 5.2 cm`, open-ground `k_relax ~ 0.055/s`).
6. **NEVER Inflate Buried E1 `bedCover > 1.16` (`Phase 25M Pass 17` Boba-Marble Failure) or Shrink Dying E2 Beads Stationary Over Black Holes (`IMG_5783` Failure):**
   - Cap `bedCover <= 1.16` strictly, fill `Side View` wave interiors with elevated E1 ridge pedestals (`H_target` up to `35 cm`) + volumetric leeward E2 under-buttress (`30–35%` of E2), and curl/subduct dying crest lips downward onto the colored sand slope before tapering bead size to zero!
