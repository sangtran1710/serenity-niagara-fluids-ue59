# V17 · Lagrangian curl checkpoint

**Visual verdict — still below Dance of Serenity.** Side view shows a raised, returning lip over a continuous bed. The face-on blue crest is still blunt, with broader bands, fewer fine folded edges and less legible secondary vortices than TARGET_01. The green side curl still loses detail in shadow. Thin edges show isolated speckle in the native crops. This is a review prototype.

[6 s color video](V17_3x4_60fps.mp4) · [Reference left, V17 right](TARGET_01_vs_V17.png) · [Native detail](Tip_Shadow_1to1.png)

| Studio | Front | Side |
|---|---|---|
| Neutral | [Front](grey_front.png) | [Side](grey_side.png) |
| V17 palette | [Front](color_front.png) | [Side](color_side.png) |

The reference board uses clean master frame 394 and V17 frame 0 with no cropping. The 1:1 detail board uses fixed windows on the returning tip and shadow at frames 60, 120, 180 and 240. Bottom row shows grey/color side and grey/color front at frame 0. The temporal windows do not track an individual grain.

## Results against review 06

1. **Height and overhang observed.** The first GPU snapshot has a 100.49 cm vertical separation in a shared 5 cm XY bin, with 27 bins above 75 cm. At the last snapshot the peak separation is 59.85 cm. Heights use every 23rd particle, alpha above 0.25, at least two bed and four plume points per bin. Both rising and returning parcels occur above Z=25 cm. This is sampled evidence of overlap, not a full occupancy proof.
2. **Tip and scale hierarchy partial.** The elevated tip reads best in profile. The front still reads as broad lobes and an oversized smooth lower bed.
3. **Continuity partial.** Both snapshots contain 525,696 persistent bed and 898,996 plume particles. No large through-holes are apparent in the grey bed. Sparse feathering and intersections remain possible. No collision, pressure or voxel density solve.
4. **Color threshold passed.** In x=[110,700), y=[140,940), front color PNG has 0 black pixels and maxRGB p05 of 25/255. Across 360 decoded frames, worst zero count is 2 of 472,000 and minimum p05 is 24. Exterior connected dither of only 0–2/255 was normalized to black before encoding. The four decoded edges are zero.
5. **Calm-bed temporal threshold passed, whole field partial.** Mean absolute RGB difference ratio d1/d10 in the lower left window x=[132,232), y=[795,895) fell from 0.4368 to 0.1757. The full ROI fell from 0.5517 to 0.3700. Bed age advanced from 6.5167 to 12.5 s across separate captures with alpha 1. Plume median alpha near ages 3.0, 4.6 and 6.1 s is 1, 0.50 and 0.003. Size stays 1.178–1.24 cm independent of age. The 3.2 s alpha curve is verified across age groups. Smooth disappearance of each individual tip remains unproven.

[Checks](checks.json) · [Video](video_metrics.json) · [Compile](compile17.json) · [Stack](issues17.json). Compile healthy, 0 stack errors, one inherited FindActors warning on User.Collide_Meshes. Encoded 810 × 1080 at 60 fps with 360 unique source and decoded frames. Standalone performance, texture swaps, pure-black texture response and square framing have not been tested.

## Implementation and replay

UE 5.9.0-61469031, L_SonatFlow_ResearchStudio_P25, one GPU emitter in NS_Scratch_V17_3DCurl_Lagrangian. A stratified burst forms two long-lived bed layers. Inverse bed flow sets a permanent pigment UV at plume birth. Four moving injection bands feed 5.4-grain-wide streams at a combined 145,000/s. A midpoint step advances the previous XYZ position with curved vortex fields, three transverse Fourier modes, cone-gated strain and a depth-dependent volume-preserving stretch. These are prescribed velocities. The numerical step, floor contact and source/sink behavior do not guarantee exact incompressibility. Live SampleTexture uses the V17 palette. Separate persistent TAA camera histories, shadow casting, transient fill lights and manual -0.4 EV were used. No master asset or level was saved.

From the repository root, with one Forge session on port 19091 (or set FORGE_PORT), run these scripts in order under Codex_UE59_Harness/V17. Use Python with requests, NumPy and OpenCV plus FFmpeg with libx264. Wait for V17 end in the editor log after each asynchronous capture. Use fresh ignored _tmp_work/V17 output folders. The asset is included. Optional build_v17.py reconstructs or updates only the scratch asset from the saved V16 base and local HLSL. Its own warmup is disabled to avoid losing the initial burst during a second warmup.

~~~powershell
python Codex_UE59_Harness/V17/analysis17.py
python Codex_UE59_Harness/V17/capture_v17.py grey
# Check both views after completion.
python Codex_UE59_Harness/V17/capture_v17.py color
# Wait for completion.
python Codex_UE59_Harness/V17/encode_v17.py
python Codex_UE59_Harness/V17/detail_v17.py
python Codex_UE59_Harness/V17/measure_v17.py
~~~
