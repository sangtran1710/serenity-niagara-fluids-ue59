# Slice 07 — review gate (lab candidate)

No asset repair, issue dismissal, score, art verdict or automatic publish.

## Stack gate

Quick frame, Niagara Preview sequence/current frame, review set, controlled
sequence, sweep and Lab push call the native stack issue reader. Captures retain
`stack_errors`, `stack_warnings`, `stack_issues`, inspection completeness,
gate mode/status/message/blocking in `capture.json`. Existing manifests remain.
Push checks again before HTTP and persists fresh evidence. A successful capture
is not technical acceptance.

Missing/invalid owner file means **warn**. Only an explicit, project-owned
`Config/ForgeReviewGate.json` enables enforcement:

```json
{"schema_version":1,"mode":"enforce"}
```

Forge never writes this configuration. There is no caller argument to enable
enforcement. Errors or incomplete inspection block in enforce; warnings remain
visible. No dismissal/fix occurs. This profile is separate from organization
policy because review validity and asset organization are different decisions.

## Multi-angle command

`VFXReview.start_vfx_review_sweep` defaults to `front`, `side`, `top_down`.
Front is negative world Y, side is negative world X (90 degrees from front),
top is positive world Z. Legacy combat remains supported. Explicit camera
coordinates on single captures remain unchanged. The front preset previously
looked almost along the side direction; this candidate intentionally corrects it.

```json
{
  "asset_path":"/Game/BlueprintLab/Effects/Example/NS_Example.NS_Example",
  "expected_world_package":"/Game/BlueprintLab/Maps/L_Review",
  "sample_times_seconds":[0.05,0.15,0.35,0.6],
  "camera_views":["front","side","top_down"],
  "random_seed_offset":58,
  "manual_exposure_ev100":0,
  "require_seed_lock":true,
  "capture_name":"MultiAngle",
  "analysis_id":"<approved analysis>"
}
```

Poll the returned job. One `Captures/NN_MultiAngle/` owns `front/`, `side/`,
`top_down/` and optional `repeat/`, group `capture.json`, contact sheet and
legacy sweep manifest. Per-view manifests and capture.json live inside each
view folder. `captures.json` has `view_set` and `view_coverage`. A single
controlled capture records `view_coverage: single_view`. Camera focus/distance,
ages, seed offset, exposure and integration step are shared; unverified authored
determinism is explicitly reported, or refused with require_seed_lock=true.
External world data and pixel repeatability are separate evidence.

## Publish boundary

No default publishing. `push_review_lab_capture` now requires
`allow_http_publish:true`, used only after explicit user authorization.
Otherwise it returns REVIEW_HTTP_APPROVAL_REQUIRED before any HTTP operation.
Use the existing HTTP bridge for each same-session view capture, sequentially
with fresh workspace revision, attaching to the same effect. Suggested names:
`03 · Front`, `03 · Side`, `03 · Top`. Never edit Tools/ReviewLab or its files.
Each push remains an independent revision-checked operation: partial imports
are reported; there is no all-or-nothing multi-sequence transaction, no silent
retry, no archive/accept action. Session capture expiry/capacity still apply.

## Expanded read-only checklist

`Niagara.audit_niagara_system_checklist` retains prior checks and adds:

| Check | Evidence / limits |
|---|---|
| dead_authored_input | Stored override/rapid-iteration value excluded by current native graph input filter. Collapsed UI alone is not dead. Stored RI may include template defaults; reports storage, not historical artist intent. |
| dead_user_parameter | All module controls/source trees plus hidden dynamic children; active consumers prevent a global dead warning. No consumer or only inactive consumers warns, with scope stated. Custom graph/renderer/DI usage is not universal dataflow certification. |
| silent_emitter | Enabled emitter lacks known active spawn candidate/event spawn; disabled renderer; disabled/missing event source. Custom emitter-update writers yield unknown. Spawn count/rate and external event production require runtime evidence. |
| spread_anisotropy | Resolved active velocity intervals: min axis span / max axis span. Default threshold0.15, configurable `anisotropy_threshold` in(0,1]. Below threshold warns flat distribution, never artistic failure. Optional `runtime_component_path`: same-asset current solo CPU position AABB, max4096 buffer positions, no tick/seek; GPU/missing data unknown. |
| external_dependency | Calls existing audit_asset_dependency_closure; `effect_root` defaults to system package directory. Lists outside roots, excluding Engine/Script. Truncated/depth-limited/registry failures unknown. |
| orphan_effect_asset | Asset Registry package referencers within effect folder; zero referencers reported, never removed/moved. Runtime string loads and external projects are not covered. |

All rows use pass/warn/unknown/not_applicable and explain why. No total score.
Read does not compile/save/repair user systems. Fixture authoring is test-only.

## Acceptance

Native tests `VFXForge.ReviewGate.*` cover warn/enforce/missing profile,
incomplete reads, active vs static-hidden controls, random box anisotropy,
orphan/reference controls and real lab Spark copies. The current Impact has
an active Embers cone consumer: ConeAngle/Direction must pass on that mixed-mode
copy. The all-Linear test changes only the owned lab copy's Embers mode before
expecting all four old cone/speed parameters to warn. Do not fabricate a global
dead verdict on the original mixed-mode system.

Real-RHI `RenderedMultiAngle` verifies actual PNGs, camera differences, shared
controls, directories, metadata and restored state. It is a neutral single
particle fixture, not visual acceptance of Spark art. Full-suite reports and
deployment hashes belong in Saved/Forge/Tools/Tests/ReviewGate and the final
Saved/Forge/Reviews/NN_ReviewGate.md gate report.
