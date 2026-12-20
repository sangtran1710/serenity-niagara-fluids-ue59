# V16 · GPU studio checkpoint

**Art verdict — FAIL against TARGET_01.** This is a review checkpoint, not a release candidate. The grey bed and raised folds read as a connected mass. The side shows a thick rising section and twin peaks. The hero still has a broad blunt lobe, too few thin returning lips and too little hierarchy. Adjacent folds darken into a large block in color. Motion changes shape and shadow position, but the traveling ridge remains more regular than the reference.

## Direct evidence

- [Reference left, V16 right](TARGET_01_vs_V16.png). TARGET_01 clean master, zero-based frame 394, scaled to 1080 square without crop. V16 color frame 0 at native 810 × 1080. Two-pixel divider.
- [Grey front](grey_front.png) and [side](grey_side.png). [Color front](color_front.png) and [side](color_side.png). Same simulation step and cameras, separate grey and V17 runs.
- [Six seconds of color motion](V16_3x4_60fps.mp4). No retiming, camera animation, frame interpolation or duplicated stills. [Decoded checks](video_metrics.json).
- In the central rectangle x=[110,700), y=[140,940), 2 grey pixels and 6,157 color pixels are exactly black. This is a color readability failure. The grey crop shows grains in the dark region. RGB alone cannot prove every cross-section hole-free. No section cut or mass-conservation test was made.
- Straight-on and side were captured in L_SonatFlow_ResearchStudio_P25 on UE 5.9.0-61469031 with a transient SceneCapture2D, cast shadows on the component and renderer, the studio's raking key and fill lights, and show-only V16 geometry. Forge's default capture helper disables component shadows. Its previews were discarded. The export zeros only contiguous exterior background dither at RGB levels 0–1. No artificial dark bands, recoloring or border crop.
- Forge hit a fatal UObject packaging error removing the unused inherited rigid-mesh collision data interface. UE restarted, the saved V16 was reloaded, and the removal was not repeated. The remaining stack warning concerns User.Collide_Meshes / FindActors. Compile health and stack health are separate. No master asset or level was saved.

## Verification

360 distinct input frames and 360 distinct decoded frames at 60 fps. The maximum channel value on all four decoded edges was 0. Median 12-frame optical flow was 15.56 px/s in the selected foreground. [Compile](compile16.json) passed. [Stack](issues16.json) returned zero errors and one warning.

[Final GPU SimCache](simcache_summary.json) returned 1,637,992 ages and colors. A stride of 401 gave 4,085 age/alpha pairs. At ages 3.5, 5.0 and 6.45 seconds the median alpha within 30 ms was 1.000, 0.504 and 0.0012. This supports a three-second fade over a 6.5-second lifetime. This is a cross-sectional sample, not an individual particle tracking test or a proof of perceived fade smoothness.

## Implementation

One scratch system duplicated from P25, with its old FLIP emitter removed. One GPUComputeSim emitter uses stratified depth samples, time-dependent planar vortex advection and a moving 3D coordinate mapping for the bed, tilted crest and smaller folds. A finite difference provides velocity. This is a kinematic volume model with persistent horizontal transport. It does not solve 3D pressure or independently transport depth. The color lookup blends original and transported coordinates through native SampleTexture and User.ColorTexture bound to T_SonatFlow_SerenityMasterPalette_V17. The masked DefaultLit grain instance was retained.

The default half-extents are 120 and 160 cm. User.BoxHalfExtentX/Y, HeroFormationScale, OverhangCurl, GroundDepthWave, GrainSize, FadeOutDurationScale and ColorMode remain adjustable. The inherited bounding box was expanded. Square framing, live texture swaps, black texture output, Standalone 1080p performance and hitch budget remain unverified. A 60 fps encoded file says nothing about Standalone frame time.

## Reproduce from the repository root

Use one UE 5.9 Editor and Forge v1.3, with the research studio loaded. Set FORGE_PORT if the Forge endpoint differs from 19091. Python needs requests, numpy and OpenCV. Use FFmpeg with libx264. Run each capture separately and wait for **V16 end** in the UE log before the next command. Temporary output stays under ignored _tmp_work/. Use fresh output directories.

~~~powershell
python Codex_UE59_Harness/V16/analysis16.py
python Codex_UE59_Harness/V16/capture_v16.py grey 1 396
# Inspect both neutral views after the completion marker.
python Codex_UE59_Harness/V16/capture_v16.py color 360 396
python Codex_UE59_Harness/V16/encode_v16.py
~~~

The committed scratch asset is ready for capture. The optional build_v16.py contains the HLSL and bindings for a fresh checkout without that asset. It refuses to overwrite V16. The capture script temporarily sets fx.Niagara.Batcher.TickFlush.MaxQueuedFrames to 1 and restores the previous value. With the default 3, repeated images were observed and rejected. The front view uses 40 degrees, fixed manual exposure and 396 warm-up steps, followed by one 1/60 s step per captured frame.
