# V18 folded GPU currents checkpoint

V18 is a disposable Unreal Engine 5.9 Niagara prototype named `NS_Scratch_V18_FoldedCurrents`. It extends V17 with one GPU emitter and a shared 3D Lagrangian velocity field. Six asymmetric source bands feed translating and dilating local vortex frames. Midpoint XYZ integration, sheared lips, extensional jets, and smooth boundary compression produce folded currents without changing the renderer or the master level.

The capture uses `L_SonatFlow_ResearchStudio_P25`, a lit masked depth-writing grain material, motion vectors set to `Precise`, temporal antialiasing, and a black 3:4 presentation border. The master level and production assets were not saved.

## Evidence

- [Six-second 60 FPS color video](V18_3x4_60fps.mp4)
- [Neutral-grey front still](grey_front.png)
- [Neutral-grey side still](grey_side.png)
- [Color front still](color_front.png)
- [Color side still](color_side.png)
- [Target versus V18 frame comparison](TARGET_01_vs_V18.png)
- [Target, V17, and V18 timeline board](TARGET_01_V17_V18_timeline.png)
- [Tip and shadow inspection board](Tip_Shadow_1to1.png)
- [Video metrics](video_metrics.json)
- [Particle and fade measurements](checks.json)
- [Optical-flow diagnostics](flow.json)
- [Compile result](compile18.json)
- [Read-only issue inspection](issues18.json)
- [Independent Anti review brief](ANTI_REVIEW_PROMPT.md)

## Measured result

The delivered clip is 810 by 1080 at 60 FPS for 6.0 seconds. It contains 360 distinct source frames and 360 distinct decoded frames. All four outside borders have a maximum RGB value of zero. The minimum interior margin above RGB 15 is 80 pixels. The median twelve-frame flow is 9.16 pixels per second.

The captures contain 1,424,692 particles, including 525,696 persistent bed particles and 898,996 plume particles. The measured peak height above the bed ranges from 75.25 to 104.87 cm across sampled frames. Plume alpha medians are 1.0 at 3.0 seconds, 0.50 at 4.6 seconds, and 0.003 at 6.1 seconds. This supports an approximately 3.2 second fade curve, though it does not prove perceptual smoothness in every tip.

The compile check succeeded with no compile errors. The read-only inspection found one inherited warning for `User.Collide_Meshes` because its rigid mesh query is missing `FindActors`. This warning was not changed during the checkpoint.

## Honest visual status

V18 is a partial improvement over V17. The profile has a stronger pulled point, a lower-right returning curl, more folded lips, and more varied color strata. It remains below the Dance of Serenity target. Several peaks read as broad or horn-like fins, the red bands are crowded and saturated, and the target's translucent feathering and quiet negative space are not matched. Grain speckle remains visible. The evidence does not certify zero pinholes, zero isolated grains, or a perceptually smooth fade.

The whole-ROI d1/d10 ratio changed from 0.3700 in V17 to 0.3559 in V18, but this is not evidence of reduced boil because raw d1 increased from 2.9608 to 4.3266. The historical lower-left calm window changed from 0.1757 to 0.3982 and therefore fails the former calm-window threshold. That window is now occupied by a moving curl. After optical-flow compensation, grey residual d1 changed from 1.191 to 1.9825. Temporal stability therefore remains unproven and may be worse in the sampled comparison.

No live material swap test, black-texture runtime test, square-crop test, or standalone 1080p performance benchmark is claimed here. The velocity field is engineered advection. It is not a pressure, incompressibility, or density solve.

## Reproduction

Run these commands from the repository root with Unreal Engine 5.9 and the VFXForge MCP session available. The included `.uasset` is the saved scratch asset, so the build step is optional for inspection.

```powershell
python Codex_UE59_Harness/V18/analysis18.py
python Codex_UE59_Harness/V18/capture_v18.py grey
python Codex_UE59_Harness/V18/capture_v18.py color
python Codex_UE59_Harness/V18/encode_v18.py
python Codex_UE59_Harness/V18/detail_v18.py
python Codex_UE59_Harness/V18/compare_v18.py
python Codex_UE59_Harness/V18/measure_v18.py
python Codex_UE59_Harness/V18/motion_v18.py
```

Wait for the V18 completion marker in the Unreal log after each capture. The scripts require Python with NumPy and OpenCV. `encode_v18.py` uses FFmpeg on `PATH`, or an explicit FFmpeg path can be supplied. The Forge helper defaults to port 19091.

The V18 scripts and HLSL sources are retained beside the evidence so the next reviewer can inspect the exact coordinate transforms, velocity field, pigment transport, fade, and capture settings.
