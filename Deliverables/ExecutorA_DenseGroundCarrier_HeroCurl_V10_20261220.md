# V10 structural representation report
- UE5.9 scratch asset: `/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV10.NS_DenseGroundCarrier_HeroCurlScratchV10`
- Representation: copied from `NS_Research_P15_CohesiveLaminarMaster_FLIP_HLSL`, using a Grid3D FLIP fluid-control emitter rather than centerline sprite ribbons.
- Material/texture residency observed by deterministic capture: `Good64x64TilingNoiseHighFreq` fully resident, 64x64 engine noise, and `T_SonatFlow_SerenityMasterPalette_V11` fully resident across 12 mips. No airborne sprite material was assigned.
- Compile/stack: `aggregateStatus=UpToDate`, `bHasErrors=false`, `bHasWarnings=false`, all listed system, particle, simulation-stage, and GPU compute scripts UpToDate.
- Captures: `Deliverables/V10_3x4/frame_0000.png` and `Deliverables/V10_Side/frame_0000.png`, each 810x1080, warmup 60 ticks, seed 42. Explicit cameras were front P-90 Y-90 and side P0 Y-90.
- Both captures are effectively black/empty. Metrics are mean_luma 0, active_coverage 0, max_rgb 0, edge ratio 0, optical speed 0.
- Verdict: representation is structurally different and technically healthy, but it does not expose a visible carrier in this isolated setup. It cannot be accepted for continuous bed + hero curl. Likely cause is the FLIP system requiring a configured volume/world input or emitter parameter contract absent from the scratch capture.
- No master edits, commit, or push.
