# Time × camera review sweep

`VFXReview.start_vfx_review_sweep` starts one asynchronous review job. Poll `poll_vfx_review_sweep`; cancel with `cancel_vfx_review_sweep`. Start requires the normal approved Knowledge analysis. Poll and cancel do not require another analysis.

```json
{
  "asset_path": "/Game/TechLab/Effects/Spark/NS_Spark_Impact.NS_Spark_Impact",
  "expected_world_package": "/Game/TechLab/Maps/L_VFX",
  "component_path": "<exact component path returned by current editor inspection>",
  "sample_times_seconds": [0.05, 0.15, 0.35, 0.60],
  "camera_views": ["side", "combat", "top_down"],
  "camera_yaw_offset_degrees": 90,
  "framing_scale": 1,
  "manual_exposure_ev100": 0,
  "random_seed_offset": 0,
  "check_repeatability": true,
  "capture_name": "TimingReview",
  "analysis_id": "<approved analysis>"
}
```

The example exposure is an explicit control, not a recommended brightness for every scene. If component_path is omitted, the review uses asset defaults and optional world transform (default origin). It never silently substitutes defaults for an unresolved component. Component mode copies overrides and world transform into the transient review component; supported scalar/vector/color values are recorded in the result. The original component's render visibility is temporarily disabled and then restored, preventing it from appearing twice. Other scene systems/actors are not isolated.

Preset directions are world-relative. `camera_yaw_offset_degrees` rotates around world Z; 0 places the side camera on negative X, 90 on negative Y (useful for an open backdrop facing that way). `framing_scale` multiplies automatic camera distance (.15–4). Both are retained by A/B. Level geometry can still occlude an angle; an image is not a visibility certificate. Runtime emitter bounds are converted from component-local to world space for both local- and world-space simulation, matching UE5.8's GetBounds contract.

## Outputs and interpretation

- A labeled `frame.png` contact sheet: columns are system ages, rows are side (horizontal), combat (45° elevation) and top-down (90° elevation).
- Original viewport PNGs and each native `sequence_manifest.json`, retaining camera/FOV/exposure/seed/source fingerprints, CPU particle samples, requested age and observed native system age.
- `sweep_manifest.json` with progress outcome, parameter context, source identity, repeatability metrics, known limits and restoration state.
- Completed poll responses can return the contact sheet as MCP ImageContent (`return_image`, default true), with the existing hash/path/8 MiB inline checks. Native PNG files remain available when inline delivery is too large.

The output lives inside the first sequence's normal `Saved/Forge/Effects/<Effect>/Captures/<NN>_<Name>/` allocation. Additional angle/repeat sequences use subsequent allocations. Clean Cache handles these outputs and refuses to run while the sweep is active. A missing/modified baseline frame after cleanup is an explicit error, never an empty comparison.

`file_written` means an artifact exists; `effect_visibility` remains `unknown` until an agent/artist inspects it. System age starts at activation; this is not each particle's age. Native age must reach the sample within 1.5 integration steps, or report that the system already completed; otherwise the sweep fails explicitly. Render/display timing and GPU latency are not certified by that check.

## Repeatability and A/B

Default repeatability runs the first camera again at all requested times. Full-resolution composited RGB differences are measured per frame. `sampled_rgb_exact`, `sampled_rgb_differs` and `not_checked` are observations for these samples only, not global determinism, effect visibility or art acceptance. Animated backgrounds and temporal rendering can contribute to differences.

Seed locking requires authored deterministic stateful emitters. With `require_seed_lock: true`, unsupported assets are refused before capture. Default false captures with an explicit warning and does not change emitter determinism flags. Data interfaces are copied, but external actors, time, object state and collision environment are not frozen or certified.

For A/B, pass a completed same-session `baseline_job_id`. The job reuses the baseline ages, view order, camera target/distance, FOV, exposure, seed and integration step. Conflicting explicit controls, different asset/world/placement, missing frames and stale image hashes are refused. Per-frame metrics and a six-row `comparison.png` show A then B. `baseline_recorded_controls_match` is separate from world/external-data/RNG comparability, which is not certified.

To inspect a transition more closely, start another job with `focus_time_seconds: 0.35` and `focus_radius_seconds: 0.10`; it samples nine frames from .25 to .45. Do not combine focus controls with explicit sample_times_seconds. This selects a detail window; it does not automatically infer an art defect or its cause. Dense frames can be reviewed for motion; sparse contact sheets alone cannot prove drag, gravity or collision quality.

## Ownership, limits and failure

One sweep owns the viewport/transient review state at a time. Other Forge child tools are refused except Knowledge and sweep poll/cancel. Avoid manual edits while a review runs; a changed source fingerprint or lost world aborts it. No asset save, PIE, Blueprint or persistent map actor is created. Cancellation/shutdown restore the camera and source visibility; partial files are retained with failed/cancelled status when available.

Limits: 1–3 unique views, 3–12 ordered ages in [0,10] seconds, at most 24000 estimated integration steps, five-minute job deadline and eight retained jobs per editor session. Cancellation is between synchronous camera batches, not within one native render batch. A/B baselines are session-owned; restart invalidates job IDs but leaves files. The existing capture allocation capacity remains 99 per effect; cleanup does not recycle identity numbers.

No visual score, performance certification or automatic asset tuning is performed by this tool.
