# Anti review · Serenity UE 5.9 · V15

**Decision — visual FAIL.** V15 is a research checkpoint on `ue59-handoff` based on `a851922`. The ground fills much of the portrait frame. The raised grains still read as a broken ring above a sheet. Work on V15 scalar values has stopped. The commercial master remains unchanged.

## Start with the images

![Dance of Serenity, V15, granular cloth](V15/Compare_Ref_vs_Render.png)

Left to right — [Dance of Serenity](../References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4) at frame 394 (6.57 s), V15 at tick 60 (1 s), [granular cloth cover](../References/ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg). These stills compare form and density at independent times. The supplied cloth cover is 720 × 1280. [Native pixel crops](V15/Compare_Detail_1to1.png) show the black gaps between orange points where the reference has a dense, shaded inner fold.

![V15 color and grey, portrait and square](V15/framed/matrix.png)

Color above grey. Each row shows portrait face-on, portrait oblique side, square face-on and square oblique side. Face-on looks down the Z axis of the XY bed. [Full portrait front](V15/framed/color_portrait/front/frame_0000.png) · [Grey side](V15/framed/grey_portrait/side/frame_0000.png) · [All eight views](V15/framed/) · [Reference map](../00_REFERENCE_MAP_READ_FIRST.md)

## Open the checkpoint

Use UE **5.9.0-61469031** and [SerenityFlowUE59.uproject](../SerenityFlowUE59/SerenityFlowUE59.uproject). In the Content Browser open `/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV15`. The saved system is the color portrait variant. The companion `NE_DenseGroundCarrier_HeroCurlScratchV15` is the source emitter. Inspect the system's embedded `GroundCarrierCPU` stack for the working module.

The [builder](V15/build_v15.py) creates new assets and writes capture files. Do not run it over the saved checkpoint. The [VM source](V15/field_vm.hlsl), [applied portrait code](V15/framed/color_portrait/applied.hlsl) and [capture parameters](V15/framed/color_portrait/43_niagara_deterministic_capture.request.json) record the experiment. The historical scripts and MCP requests contain workstation paths and analysis IDs. They are research records, not a portable unattended setup. To check the boards offline from the repository root, run `python Deliverables/V15/lead_review.py` with Pillow. This verifies the eight PNGs, manifests and diagnostics and regenerates the boards.

## What changed

- **V8–V12.** Complementary sampling collapsed V8 into a diagonal in a [float32 test](V13/sampling_test.json). V9 showed a column. A zero hero rate in a source script is a possible cause, unconfirmed for V9. Both V10 FLIP views were black. A missing input is a hypothesis. V11 and V12 stopped at resource inspection. The stock material did not explicitly enable Niagara mesh usage.
- **V13.** Independent coordinates restored a broad bed. The [side view](V13/side/frame_0000.png) exposed a floating arc.
- **V14–V15.** A single CPU emitter generates a staggered bed and an extruded spiral. V15 blends the root into the bed. The grey side view still exposes a porous dome. The front lacks a slender camera-facing tip. Isolated grains remain. [Independent QC](V15/IndependentQC.md) covers the original views. Moving the side camera back fixed the original portrait clipping. The front hashes did not change.

## Why it fails

The spawn code partitions a repeating 60,000-ID sequence into 46,800 bed points and 13,200 ridge points. Each of 240 × 55 ridge cells gets one randomized radial offset. This leaves spacing unconstrained across the thickness of the turn. The additive unlit sprite draws a darkened color band for the valley and cannot produce geometric self-shadow. The image shows gaps. Actual volume occupancy has not been measured. A spawn-time shape alone cannot demonstrate continuous flow or a slow death sequence.

| Check | Result and evidence |
| --- | --- |
| Compile and stack | Four variants healthy with zero reported stack issues. [Post-save check](V15/archive_check/) also passed in the same editor session. |
| Framing | [Eight corrected PNGs](V15/framed/checks.json) have RGB 0 on all four edges. The new post-save portrait capture matches the reviewed PNG [byte for byte](V15/archive_check/hashes.json). Reopening in a fresh editor has not been tested. |
| Art | **FAIL** on bed-to-fold continuity, occupied cross-section, shadow, tip and grain spacing. No approval to merge into master. |
| Artist controls | Zero exposed User parameters. Grey and aspect are compile-time substitutions. The black frame border does not prove black texture behavior. |
| Motion and runtime | The original matrix has one frame per view. A [two-second V15 clip](Stage1_Preview/V15_3x4_Preview.mp4) now shows increasing brightness with little change in shape. [Preview checks](Stage1_Preview/README.md) cover encoding and timing. Fade, SimCache, live texture replacement and standalone performance remain unverified. |

## Review requested from Anti

Please assess whether the next scratch test should sample a connected folded volume at controlled spacing and use depth-writing grains under a fixed light. Compare a grey cross-section, an oblique view and the face-on view before adding color. The decisive question is whether the dark pocket contains coherent shaded grains and whether the crest tapers toward the camera while remaining attached to the bed.

[Stage diagnosis](Stage_DenseGroundCarrier_HeroCurl_Status.md) · [Reference analysis](DanceOfSerenity_Reference_Analysis.md) · [Art review record](../VFX_ArtQC/Tasks/DenseGroundCarrier_HeroCurl_V15/ArtReview.json)
