# Layer intent and review readiness — slice A

Current lab art closure also requires [phase-aligned visual comparison](04_VisualComparison.md). The closure recomputes PNG proxies and cannot pass on seven caller-authored rubric rows alone. Warn/enforce policy and runtime/performance unknowns are unchanged.
Lab candidate only. No TechLab deployment or art mutation.

## Contract
Knowledge.create_visual_analysis accepts optional layer_contract. Existing analyses stay valid without it. The closure tool reports missing/legacy contract as unknown; it does not invent intent or modify assets.

```json
{
  "schema_version":1,
  "unlisted_light_emitters":"forbid",
  "layers":[{
    "role_id":"source_light",
    "emitter_handle_id":"GUID_FROM_INSPECTION",
    "renderer_type":"light",
    "provenance":"user_stated",
    "birth_trigger":"onset",
    "allow_light":true,
    "expected":"One short light at the cone head",
    "position":{"space":"simulation","parameter_owner":"User.SpawnHeight","expected":"At emission source"},
    "evidence_refs":["User requested source-cone lighting"],
    "forbidden_changes":["Do not add per-spark lights"],
    "protected_choices":["Keep the existing warm palette"],
    "phase_expectations":[{"start_seconds":0,"end_seconds":0.2,"expected":"Short source flash"}]
  }]
}
```

Use actual handles, never emitter display names as identity. renderer_type is light/sprite/mesh/ribbon/any. birth_trigger is onset/collision/death/continuous/unspecified. Event roles need source_emitter_handle_id and exact source_event. evidence_refs are bounded caller-declared references, not authenticated human messages. Provenance inferred/unresolved is not user-confirmed. Phase and position text record expectations for review; they are not runtime measurements. allow_light is a permission; renderer_type=light additionally requires an enabled light renderer. Unlisted light prohibition applies to enabled emitters/renderers.

## Closure
VFXReview.check_vfx_review_ready takes:
- asset_path;
- optional persisted analysis_id;
- optional art_review object containing record_vfx_art_review arguments, including capture_manifests,reference_image,repair_iteration,criteria and optional effect_axes.

It resolves the current inventory and diagnostics, reads Knowledge's stored analysis, validates the asset identity and reuses art review file/source/hash validation without writing a sidecar. Missing evidence is explicit, not approval. Supplying an art_review request does not prove images were viewed. Existing record_vfx_art_review still writes append-only sidecars.

Output categories: technical,intent_coverage,visual_evidence,runtime,performance, each status plus reason. Runtime/performance stay unknown in A; no particle count is converted into GPU time. handoff_ready means technical + authored intent coverage + current art evidence checklist are complete, for HUMAN review. production_ready and visual_approval_granted remain false.

Knowledge analysis approval is an agent workflow gate, not human acceptance. Draft analyses do not produce intent pass. Asset/analysis/art identity mismatches refuse.

## Camera coverage
Both presets and explicit camera captures must provide camera_location and look_at_location. Labels alone do not count. Directions are camera-minus-target (viewpoint relative to effect). Presets use world front(0,-1,0),side(-1,0,0),up(0,0,1). Explicit cameras require effect_axes {front,side,up} in world coordinates. Axes must be finite,nonzero and orthogonal. Exactly three distinct viewpoints within10 degrees of the axes are needed. Occlusion and screen coverage remain unverified; camera coverage is not visibility certification.

## Policy
Config/ForgeReviewGate.json may contain {"schema_version":1,"readiness_mode":"enforce"}.
Missing/malformed policy or readiness_mode other than enforce defaults to warn. Existing mode=enforce applies to the stack gate and does NOT enable readiness enforcement. This code never writes owner configuration.
Enforce affects this closure call's blocking/result only. It does not add a hidden block to legacy mutation, publishing or UI flows.

## Agent procedure
Read brief and record layer ownership before editing. Preserve accepted choices. After editing, obtain current diagnostics and matched temporal views, inspect actual images, then submit the seven art criteria. Call closure before the final handoff. Report unknown categories instead of treating compile/save as artistic or performance acceptance. Stop after the bounded repair attempts in existing art review. This protocol does not technically control model prose.

## Limits
No autonomous aesthetic scoring, live cohort certification, profiling collector, UI redesign, scene/FX mutation or installation. CPU/world collision and GPU timing are later slices. Built-in native birth modules are recognized by exact native paths; custom births remain unsupported coverage rather than inferred.

