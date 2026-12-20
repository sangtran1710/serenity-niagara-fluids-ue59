# Measured reference comparison — lab candidate

Extends `VFXReview.record_vfx_art_review` and the art_review payload of `check_vfx_review_ready`. It reuses owned capture manifests, PNG decoding, image hashes, source revision, compile/stack and three-view checks. Existing preview image comparison remains unchanged: that tool uses display-byte max-channel masks; this profile explicitly uses sRGB-linearized absolute RGB clean-plate differences for its value/color proxies.

**Changed handoff rule:** seven caller-authored pass rows alone cannot set handoff_ready. Missing visual_comparison is accepted as a legacy receipt but reports incomplete_evidence. A measured warning forces needs_repair even when all caller rows say pass. Unknowns cannot complete. No writes to FX, camera, config, source assets or ReviewLab; no publication. Warn remains the default owner policy, enforce only by the existing readiness_mode opt-in. Other writers/publishers and model prose are not globally intercepted.

## Agent loop

1. Read the reference sequence, identify actual onset and record observed facts separately from inferred implementation. Do not infer disc/cone or full 3D topology from a single view. Establish fixed ROIs/scale, phases and brief-specific tolerances before editing. Use the relevant playbook shape, timing and value/contrast notes.
2. Establish primary silhouette and timing with simple rendering before detail/glow. Capture onset, peak, travel and decay with identical integration/seed/exposure settings across views. Obtain matched clean background plates for both reference and render. Never substitute a black image for a nonblack production scene. A static watermark can cancel only when it is identical in the reference plate; moving overlays/occlusion cannot be recovered automatically.
3. Open actual frame images and inspect a clip/adjacent frames for flicker. Review grayscale and gameplay distance; contrast on bright and dark backgrounds remains separate visual QC. Capture does not prove viewing. A hash or a proxy pass is not artistic approval.
4. Submit the seven existing criteria and visual_comparison below. Reference and clean-plate hashes must be declared, not only paths. File data is decoded and measured again during Record and read-only closure. A different single reference_image than the first phase reference refuses.
5. Read silhouette/timing/color_contrast status and exact metric errors. Fix one causal group. For repairs 1..3, pass the previous output target_contract_sha256 inside visual_comparison. Changing reference content, phases, target expectations, ROIs, registration/color claims, alignment or tolerances invalidates that pin; it cannot silently complete the old target. Candidate image paths/hashes and observed feedback may change. Repeating repair_iteration=0 or starting another target is still caller controlled, not an authenticated global budget.
6. Recapture, open the result and record another review. At iteration 3 with a failure, stop automatic parameter changes and report the evidence. Only current full coverage plus all measured categories passing can complete the human-review checklist. User art acceptance and production performance remain separate.

## Request extension

All fields below are explicit. Values shown are illustrative **not universal art tolerances**. Every pair has an expected reference observation and an observed candidate description. `interpretation` is observed/inferred; neither proves authorship.

```json
{
 "visual_comparison":{
  "capture_index":0,
  "reference_onset_seconds":0,
  "capture_onset_seconds":0,
  "alignment_tolerance_seconds":0.008,
  "foreground_delta_threshold":0.02,
  "reference_roi":{"x":100,"y":100,"width":800,"height":800},
  "capture_roi":{"x":100,"y":100,"width":800,"height":800},
  "controls":{
   "matched_projection_and_scale":true,
   "matched_exposure_and_display_transform":false
  },
  "thresholds":{
   "extent_error_max":0.08,
   "occupancy_error_max":0.05,
   "aspect_log_error_max":0.15,
   "energy_profile_error_max":0.15,
   "peak_time_error_seconds_max":0.017,
   "chromaticity_error_max":0.12,
   "luminance_error_max":0.08,
   "clipped_fraction_error_max":0.05
  },
  "pairs":[
   {
    "phase":"onset",
    "frame_index":0,
    "reference_age_seconds":0,
    "reference_image":"D:/References/onset.png",
    "reference_png_sha256":"<actual SHA256>",
    "reference_background":"D:/References/clean.png",
    "reference_background_sha256":"<actual SHA256>",
    "capture_background":"D:/Lab/clean.png",
    "capture_background_sha256":"<actual SHA256>",
    "expected":"Reference observation at this age, with source anchor and shape target",
    "observed":"What the candidate actually shows; avoid generic pass statements",
    "interpretation":"observed"
   }
  ]
 }
}
```

The abbreviated example needs at least four entries before use: all phases onset → peak → travel → decay in order, 4..12 strictly increasing aligned ages, unique capture frame indices 0..29 from a single comparable camera. A reference video only establishes a comparison view; the other two capture views still need the caller visual rubric. The selected camera must be registered with fixed ROIs/scale; no per-frame fitting, auto-recentering, exposure normalization or time warping is performed.

Absolute source age minus its explicit onset defines aligned age. Capture ages come from manifests; reference ages are declared. Pre-roll may have negative aligned age with nonnegative source ages. Time tolerance is <=0.05 s. The onset sample must cover zero/pre-roll within tolerance for timing to become known. A unique sampled energy peak must be interior and the reference peak must be labelled peak; missing/boundary/tied peaks remain unknown. For an immediate burst, include a genuine pre-roll sample rather than inventing a missing peak. Sparse peak timing is not a subframe estimate.

## Metrics and statuses

- **Silhouette proxy:** thresholded clean-plate difference bbox width/height divided by fixed ROI dimensions, bbox aspect, selected occupancy. Compare maximum extent/occupancy absolute differences and absolute log aspect ratio. An empty/nonempty mismatch warns. Two nonempty corresponding samples and caller-confirmed registration are required. ROI border contact makes this category unknown, not a measured complete silhouette.
- **Timing proxy:** absolute difference between normalized sampled delta-energy curves; sampled peak age difference. Energy is selected absolute linearized delta luminance per ROI pixel. Each curve is normalized by its own sampled maximum, so amplitude remains a separate color/value check. Ties or missing bracketing samples remain unknown.
- **Color/contrast proxy:** maximum L1 RGB chromaticity error of selected absolute differences, mean selected delta luminance error, and selected image-pixel clipped fraction error (any display channel >=250/255). These are display-image statistics, not material RGB, radiometric emission, HDR highlights or recovered physical lighting. Unknown reference exposure/display transform keeps this category unknown even if numbers happen to match.

Foreground selection uses abs(sRGB-linearized image RGB minus plate RGB), luminance weights 0.2126/0.7152/0.0722, strictly greater than the declared threshold. Bloom, smoke, shadows, exposure/background drift and other scene changes may enter the mask; no semantic particle isolation is claimed. Matching bbox/occupancy can miss a wrong topology or disconnected sparkle layer. Agent visual inspection and the seven criteria remain mandatory.

All reported control confirmations and reference alignment are caller claims, explicitly unverified. The target pin prevents accidental changes within a declared repair chain, not a malicious caller resetting it. There is no aesthetic score and no authenticated proof of image viewing. No single-view reference can certify 3D reconstruction.

## Bounds and evidence

Opaque 8-bit PNGs interpreted as sRGB only; alpha compositing and high-bit-depth conversion refuse. Image/plate dimensions must match per side; reference and capture may have different dimensions with their declared fixed ROIs. Decode limit 16 Mpixels/64 MiB per PNG, cumulative 96 Mpixels, four decodes per pair, 8-second checked processing budget. Existing art sidecars remain append-only. Full image identities, per-phase measurements, errors, tolerances and pinned contract digest are recorded; no implicit threshold defaults. Decode and pixel-loop work is not interruptible mid-call.

Tolerances are finite: extent/occupancy/energy/luminance/clipped errors 0..1; log aspect 0..4; chromaticity L1 0..2; peak error 0..10 seconds. Mask threshold 0.0001..0.5. Whole-pixel ROIs have width/height >=2. Unknown/malformed inputs must never produce a ready receipt. Existing current-source, technical and multiview checks continue to apply.

Tests cover known pixel geometry; identical positive phases; elongated shape, delayed peak and wrong-color faults; ROI clipping; unknown exposure; changed capture/reference hashes; bad time alignment; target-pin changes; actual Record integration, single-view rejection, caller-pass override and bounded repair handling. These are controlled oracle fixtures, not production Landing Sparks art acceptance.
