# Dense Ground Carrier and Hero Curl · UE 5.9 scratch review

**V15 fails art review. Do not merge.** The central ridge reads as a stippled ring, with an open dark pocket beneath the upper arc. The neutral view reproduces the defect. The tip lacks a coherent tapered silhouette. The bed still shows rows, voids and isolated points. Scalar tuning has stopped.

## Evidence

- [Reference, V15, cloth](V15/Compare_Ref_vs_Render.png) and [native pixel crops](V15/Compare_Detail_1to1.png). Left is TARGET_01 frame 394 at 6.57 s, middle is V15 at simulation tick 60, right is the supplied project cover (720 × 1280). These are independent shape comparisons, with no temporal synchronization or grading. [Six reference timestamps](V13/master_times.jpg) are frames 54, 240, 394, 498, 668 and 882. [Cloth board](V13/board.jpg).
- [Eight framed views](V15/framed/matrix.png). Color above grey. Left to right are portrait face-on, portrait side, square face-on, square side. Face-on looks down the world Z axis onto the XY bed. Side is oblique. [Original independent QC](V15/IndependentQC.md) refers to the earlier side camera. Its edge failures are retained for comparison.
- [Camera correction](V15/framed/checks.json). Only the oblique camera moved back. All eight framed PNGs match their manifests and have maximum RGB 0 on every outside edge. Original and corrected fronts are byte-identical. Run python Deliverables/V15/lead_review.py from the repository to verify and regenerate the boards.
- [Source](V15/field_vm.hlsl), [scratch builder](V15/build_v15.py), [reframing script](V15/framed/resume.py). Scratch asset /Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV15 was saved with its source emitter for the Git handoff in color portrait. [Post-save verification](V15/archive_check/hashes.json) matched the reviewed frame in the same UE session. The master was unchanged.

## What failed

V8 paired complementary multipliers on the same integer ID. A [float32 isolation test](V13/sampling_test.json) put 5,999 of 6,000 samples within 0.001 of the diagonal. V9 copied a system for which a script had set hero spawn to zero. The actual V9 rate was not independently verified. V10 produced black frames. The missing world input explanation remains hypothetical. V11 and V12 were resource evaluations only. The engine material had no explicit Niagara mesh usage flag. No engine asset was edited.

[V13](V13/field_vm.hlsl) recovered a broad area, but the [side view](V13/side/frame_0000.png) exposed a floating arch. [V14](V14/field_vm.hlsl) used an extruded ridge. V15 blends the root into the bed. The source still partitions the 60,000-ID cycle into 46,800 bed samples and 13,200 ridge samples. Each of the 240 × 55 ridge cells has a single random radial offset. No constraint fills the cross-section or preserves grain spacing where area expands. The additive unlit SphereMask sprite cannot produce true self-shadow. The darkened valley is a color multiplier. No depth or occupancy measurement proves the cavity is entirely empty.

## Decision and limits

Four V15 compile responses are healthy with every script up to date and four complete stack checks report zero issues. Engine 5.9.0-61469031, ue59-handoff at a851922. These are single-frame isolated diagnostics. Aspect and grey are substituted before compilation. Live User controls, texture swapping, true-black texture output, slow fade, SimCache and standalone frame rate remain unverified. No motion or delivery approval follows from this review.

Any new implementation should first demonstrate a filled section through a fold sampled by local area and thickness, connected to the same bed, with depth-writing grains under controlled light. Test a neutral section and oblique capture before introducing color. Do not tune the V15 constants further.

## Sources consulted

The D drive and ADMIN paths did not resolve. Local copies under the sibling VFXForge-Suite were found and read. See V14/receipt_EFFECT_RECIPE_INDEX.json, V14/receipt_verified-techniques.json (0012–0014), V14/receipt_19_Niagara_Scratch_Pad_Custom_HLSL.md, V14/receipt_04_Niagara_Simulation_Stage_Debugging.md and the Field Guide note 10. Blend Mode là Quyết Định Render Path.md. These cover graph bindings, stage debugging and rendering behavior. They supply no specific granular fold solution.

