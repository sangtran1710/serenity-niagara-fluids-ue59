# V9 Dense Ground Carrier + Hero Curl scratch report

- Engine: UE_5.9, project `serenity-niagara-fluids-ue59`
- Scratch asset: `/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV9.NS_DenseGroundCarrier_HeroCurlScratchV9`
- Hypothesis: copying V8 preserves its dense carrier and hero-curl emitter structure while allowing neutral-grey isolated capture to verify the target hierarchy.
- Structural result: V9 compiles as a copied Niagara system, but the neutral-grey capture shows a single straight, rectangular vertical particle column. It has dense coverage, yet no continuous ground bed, no turn-up, no filled hero curl, no camera-ward tip, and no deep crevice hierarchy.
- Capture: `Deliverables/V9_NeutralGrey_3x4/frame_0000.png`, manifest `CaptureManifest.json`, 810x1080, isolated preview, warmup 60 ticks, seed 42, explicit camera X0 Y0 Z435, P-90 Y-90, FOV60.
- Metrics: mean_luma 0.04316, active_coverage 0.10077, max_edge_touch_ratio 0, four_edge_clean true, median optical speed 0 at single frame.
- Visual verdict: FAIL for Dense Ground Carrier + Hero Curl. This is a structural failure, not a scalar polish issue. V8/V9 representation is a vertical ribbon/column and cannot satisfy the required bed-to-curl silhouette without changing emitter geometry/placement and camera framing.
- Add-emitter attempt: rejected with `EMITTER_ALREADY_EXISTS` for `HeroCurlCPU`, confirming V9 inherited the existing V8 hero handle rather than adding a new structural hero. No master asset changed, no commit/push.
