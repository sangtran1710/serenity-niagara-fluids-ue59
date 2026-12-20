# Niagara automation in UE 5.8.3

Target: VFX_TechLab_58. Candidate built against installed UE 5.8.3, CL 58210709. Do not install these binaries into UE 5.3.

## Stack issues

`get_niagara_stack_issues` now includes `stage`, `native_severity`, `category`, `diagnostic_source`, and `is_compile_diagnostic` on each issue.

Native required-SystemState validation runs on **SystemUpdate**, not SystemSpawn. Its native implementation matches the script asset path. Forge isolates referenced scripts to avoid changing shared source objects, so the isolated function calls must retain their original script asset identity. This fixes the false missing-required-module report without changing the source asset.

A genuinely missing required template module is reported as `severity: warning`, `native_severity: error`, `category: template_validation`. Other native errors retain their severity. A cached native stage compile-error issue is marked `category: cached_compile_status`; use `VFXReview.get_niagara_compile_diagnostics` to inspect compiler evidence and pending state. Stack validation alone never certifies compilation, rendered appearance, or runtime performance.

The reviewed Info dismissal feature is included. It continues to accept only exact reviewed native dismissible Info identities. It cannot dismiss Warning/Error merely because presentation severity changed.

## PIE modal handling

`start_pie_viewport_capture_sequence` refuses loaded Blueprint compile errors and returns their object paths in `blueprint_compile_errors`. Active artist transactions and already queued play requests are refused.

Startup is performed from the sequence tick. Both queuing the play request and consuming `StartQueuedPlaySessionRequest` occur within a scoped `GIsRunningUnattendedScript=true` guard. Guarding only `PlayMap` is insufficient because that function queues work. The flag is restored before returning from startup, including rejected-start paths. No persistent app-wide unattended/automation setting is enabled.

If native PIE compilation creates Blueprint errors during startup, the sequence aborts and requests PIE shutdown/state restoration. Inspect sequence status and failure_reason; suppressed dialogs do not count as successful captures. Existing external plugins can have their own modal behavior; this specifically addresses the native Blueprint compile dialog.

## Actual stack visibility

`get_niagara_module_inputs` reads the existing native System ViewModel only. It maps canonical and aliased input handles to their function node. `is_hidden_in_stack` describes filters, while `is_collapsed_in_stack` describes collapsed ancestors. Collapsed and hidden are separate states.

Graph dependencies such as `Particles.*` and `Transient.*` that are neither Module inputs nor static switches are explicitly marked `graph_dependency_not_stack_input`. Unknown values are retained when no live model exists or an input has not been materialized by the native UI; the specific reason is provided. The response adds `live_stack_available` and `live_stack_traversal_complete`. Forge does not manufacture UI visibility from graph visibility or open a tab as a side effect.

## Editing with the Niagara tab open

`set_niagara_module_input` and `set_niagara_renderer_property` accept optional `allow_live_editor: true`. Default false retains the old writer lock for existing callers. Other asset writers remain unchanged.

The opt-in requires the exact native SystemAsset ViewModel for the same system, and no active artist transaction or outstanding Niagara compile. Native system editors edit the original System asset, so the normal transactional writer edits that exact model-owned system. Existing stack roots are refreshed; the tool does not close/reopen the tab or call RefreshAll, which would request another compile.

Use `save_asset: false` when the Artist has unsaved changes. Saving a dirty open asset is refused with `LIVE_EDITOR_DIRTY_SAVE`, because a package save would also persist unrelated artist edits. The existing per-writer compile, readback and rollback checks continue to apply.

## Flat nested curve helpers

Existing `get_niagara_module_input_curve` / `set_niagara_module_input_curve` remain available for direct curve dynamic inputs. Two new helpers handle multiple curves and nested dynamic inputs:

```json
{
  "toolset_name": "Niagara",
  "tool_name": "get_niagara_curve_data",
  "arguments": {
    "asset_path": "/Game/TechLab/Effects/Spark/NS_Spark_Impact",
    "emitter_name": "MainStreaks",
    "stage": "ParticleUpdate",
    "module_name": "ScaleSpriteSizeBySpeed"
  }
}
```

The result contains `curves: [{curve_id, curve_path, class, writable, channels:[{name,keys:[{time,value,interp}]}]}]`. Use the returned exact curve_id; do not infer it from a display name. The read helper does not require a Knowledge authoring analysis.

```json
{
  "toolset_name": "Niagara",
  "tool_name": "set_niagara_curve_keys",
  "arguments": {
    "asset_path": "/Game/TechLab/Effects/Spark/NS_Spark_Impact",
    "emitter_name": "MainStreaks",
    "stage": "ParticleUpdate",
    "module_name": "ScaleSpriteSizeBySpeed",
    "curve_id": "<exact ID from the read result>",
    "channels": [{"name":"x","keys":[{"time":0,"value":1,"interp":"linear"},{"time":1,"value":0.1,"interp":"linear"}]}],
    "save_asset": false,
    "analysis_id": "<fresh valid Knowledge authoring analysis>"
  }
}
```

The writer accepts Float, Vector2D, Vector3, Vector4 and Color DI channels. Each supplied channel has its own strictly increasing keys (1-256). Only supplied channels are replaced; other channels, sampling/index links, graph topology, curve default values and extrapolation remain. Cubic keys use automatic tangents. The LUT is rebuilt, the system compiled and channels compared with intended values before success.

The helper edits existing system-owned DI overrides only. It does not create curves, edit shared script defaults, or modify external CurveAsset resources. Traversal is bounded to 16 nested dynamic-input levels / 256 function nodes and reports incomplete scope. The curve writer still requires a closed Niagara tab; live opt-in is intentionally limited to the two requested writers above.

## Verification boundaries

Native automation tests cover source-preserving stack inspection, a genuine missing required module, old curve writer regressions, multiple Vector2D curves with independently keyed channels, Color curves, live ViewModel input and renderer writes, default lock refusal, dirty-save refusal, real native Blueprint dialog suppression, and persisted Info dismissal in a fresh process.

Native ViewModel tests use a registered test editor instance rather than a visible artist tab. Full rendered PIE capture and visual verification in the user's live editor remain separate acceptance checks after loading the candidate DLL.
