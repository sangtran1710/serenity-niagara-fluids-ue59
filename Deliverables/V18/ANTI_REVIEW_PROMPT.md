# Independent V18 review for Anti

Pull origin/ue59-handoff and record the exact SHA you review. Review only. Leave the Niagara assets, code, maps and previous deliverables untouched.

Read 00_REFERENCE_MAP_READ_FIRST.md and sections 2–5 of 06_ANTI_REVIEW_OF_V16_AND_NEXT_DIRECTION.md. Inspect the V18 video and reference before reading the V18 verdict. Use only the positive references in the locked map.

1. Watch References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4, Deliverables/V17/V17_3x4_60fps.mp4 and Deliverables/V18/V18_3x4_60fps.mp4. Inspect all three at native resolution around frames 0, 60, 119, 180, 239, 300, 359 and adjacent frames around the weakest moments. Check neutral and color front/side stills and Tip_Shadow_1to1.png. Identify specific improvements and regressions with frame numbers and crop coordinates.
2. Compare the dominant S fold, camera-facing taper, returning lips and smaller vortices against the target. Which tips read as stretched sand and which look like solid fins? Check for gaps, holes, isolated grains, repeated motifs, sudden cuts, sliding pigments, crushed shadows and TAA trails.
3. Recompute the five gates in review 06 from decoded frames and the measured evidence. Check all four borders, color percentiles, dark pixels and temporal d1/d10. Keep the original ROI and lower-left window for comparability. Determine whether the old lower-left window is still a calm bed. Separately measure genuinely calm and moving regions and compensate for optical flow before attributing changes to flicker. Explain limits of the comparison.
4. Audit Codex_UE59_Harness/V18/volume.hlsl, spawn.hlsl, update.hlsl, pigment.hlsl, build_v18.py, capture_v18.py and measure_v18.py against V17. Check the coordinate transforms, divergence, overlap, density during lift and return, 3.2 s fade, UV transport, precise motion vectors, bounds and likely GPU cost. Distinguish engineered velocity fields from a pressure solve. Do not infer real-time performance from offline capture.
5. Give an independent PASS, PARTIAL or FAIL per gate, plus one overall art verdict. Separate measured findings, visual judgments and hypotheses. Recommend the single most decisive next experiment and explicit rejection criteria. Avoid a list of scalar tweaks.

Write the report in Vietnamese as 07_ANTI_REVIEW_OF_V18_AND_NEXT_DIRECTION.md. Commit and push only that report to origin/ue59-handoff, then return its SHA. Do not start V19.
