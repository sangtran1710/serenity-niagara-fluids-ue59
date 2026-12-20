# Art review evidence gate (lab candidate)

Current lab extension: [Measured visual comparison](04_VisualComparison.md) is required for handoff_ready. Legacy critique rows alone now remain incomplete. A measured mismatch overrides caller pass; missing comparable color controls remain unknown. See that document for the current numeric proxy contract and its limits; earlier descriptions below refer to the original evidence-only slice.

A successful capture or compile is not art acceptance. This addition records a caller review; it does not infer beauty from pixels or prove the agent actually viewed them. No automatic FX edits or Lab publication occur.

## Required agent loop

1. Read the reference and agree measurable expectations before changing FX: silhouette and aspect, motion/sliding/collision, onset/decay, color, source glow/light position, reference match, protected authored choices. Record expected vs observed, not a score.
2. Inspect native stack/compile diagnostics. Never dismiss issues to obtain a clean result.
3. Capture `capture_vfx_review_sequence` separately for `camera_view: front`, `side`, `top_down`, with `continuous_simulation: true`, identical `sample_times_seconds`, `manual_exposure_ev100`, `random_seed_offset`, simulation step, and source revision. Coverage now derives from recorded camera/target poses, not labels. Explicit cameras require finite orthogonal `effect_axes`; see [LayerReviewReadiness.md](LayerReviewReadiness.md). Visibility/occlusion remain unverified.
4. Actually open images and compare the same phases against the reference. For flicker, inspect adjacent frames or full-rate video as well; sparse images alone cannot certify flicker-free playback. Frame times are simulation ages, not labels proving a completed seek.
5. Call `record_vfx_art_review` with `capture_manifests` (1..3 owned sequence_manifest.json paths), `reference_image` (local bounded PNG), `repair_iteration` (0..3), and exactly seven `criteria` rows: shape, motion, timing, color, integration, reference_match, preservation. Each row has status pass/fail/unknown, expected, observed and evidence [{capture_index,frame_index}] (zero-based). Motion and timing require two distinct sample ages. Only preservation permits not_applicable, with an explanation.
6. If needs_repair, change one causal group within user-authorized art scope, recapture and critique again. If incomplete_evidence, collect missing evidence; do not call it passed. At iteration 3 with a remaining failure, stop automatic repairs and report the evidence for art direction. The iteration number is caller-recorded, not a persisted global attempt budget.
7. Only ready_for_human_review permits a claim that the evidence checklist is complete. User approval, full-rate visual QC and measured performance/production readiness are separate.

## Texture artifact evidence

For visual handoff include `texture_artifact_checks`, an array with one row for each ID advertised by `record_vfx_art_review`. Use `{id, status, observed, evidence}` with the same zero-based frame references as the rubric. A failed row marks the review as needs_repair. Missing or unknown checks leave handoff incomplete. Use not_applicable with a carrier-specific reason. Existing callers can still record reviews while adopting the field.

A swimming or mip-shimmer pass requires two distinct frames from the same progressing continuous capture. A mip-shimmer pass must also cite another recorded camera distance. Check that the footage actually shows the intended carrier or camera moving, and that the sampling covers the suspected flicker. Distance and timing metadata are evidence bounds. The reviewer still inspects the pixels.

Material edit receipts include a texture-artifact checklist with status unreviewed after content commit. Save and compile stay available for iteration. The handoff gate is implemented in the Forge Art Review path. Standalone Material work can use the same checklist with representative rendered evidence. UE 5.8.3 lab tests cover the gate, including missing evidence, invalid references, temporal coverage and artifact failure. The legacy UE 5.3.2 toolset lacks the review endpoint in this port.

## Technical behavior

Legacy sequence defaults remain independent samples. Continuous mode reinitializes once inside the recorded segment and increases DesiredAge on that instance. Bounds/warmup sampling occurs before it and can reset. Bounded seek retries and observed instance ages determine simulation_progress_verified; unavailable, stalled or inaccurate ages do not pass temporal coverage. This is sparse temporal sampling, not full-rate video or persistent particle ID tracking.

Capture receipts begin art_review_status=not_reviewed and handoff_ready=false. The new review tool checks owned capture directories, frame hashes, matching schedules/seed/exposure, source revision and fresh native stack/ready-to-run state. It appends art_review_NN.json and never overwrites a critique. Warn/enforce stack configuration remains unchanged. The art checklist is advisory: other tools remain callable and publishing does not implicitly enforce this new gate.

Reviewer statements and locally editable manifests are not cryptographically authenticated. No pixel-based shape/aspect detector or autonomous artistic repair policy is implemented. These limitations must be disclosed; complete evidence is not proof of artistic quality. Slice A adds optional layer contracts and read-only `check_vfx_review_ready` closure. It reuses the same strict compile/stack diagnostics; warning-only stacks do not pass. Runtime/performance are separate unknown categories. Owner readiness enforcement is independent of stack enforcement; legacy writers/publication are unchanged.
