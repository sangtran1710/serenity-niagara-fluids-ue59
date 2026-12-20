# Material Function extraction — trial workflow
Current status: Package4 technical acceptance completed for the documented initial adapter scope on UE5.8.3 and UE5.3.2 in isolated trials. Final-DLL native/failure/regression and real MCP write/refusal/recovery/different-process reload evidence are recorded in PACKAGE4_ACCEPTANCE.md. Production deployment is NOT performed; this is not universal shader, art or performance certification.
Read the isolated project's PACKAGE4_ACCEPTANCE.md for current acceptance; historical plugin reports are not certification for another build.

1. Verify project/session, discover the Material toolset and approve a Knowledge analysis.
2. Begin a fresh Material edit session. Inspect graph GUIDs, then call stage_extract_material_function with either node_guids OR comment_guid and a new /Game/ destination_package.
3. Review returned selected_node_guids, source_owned_parameter_guids and candidate_fingerprint. Unsupported nodes/types/overlapping comment regions are refused. Parameter nodes remain in the source.
4. Call preview_extract_material_function to explicitly compile owned baseline/replacement and render a scoped sphere comparison. Examine returned images and limits; this does not certify all cameras/platforms.
5. Create and approve a matching MaterialAnalysis plan, then call approve_extract_material_function with the exact returned fingerprint and selection.
6. Call commit_material_edit with save_asset=true and the same session, approved MaterialAnalysis plan and Knowledge analysis. It rechecks approval, source bytes, clean saved state, destination, paths and asset editor ownership before staging/publishing both assets. Inspect success/saved, journal_id and disk_publication. Reopen in an independent process for separate evidence. Do NOT bypass refusal with Python or save transient candidates yourself. Cancel to discard candidates; evidence remains under Saved.

Example (replace tokens/GUIDs with actual inspection values):
```json
{
  "toolset_name": "Material",
  "tool_name": "stage_extract_material_function",
  "arguments": {
    "edit_session_id": "<fresh-session>",
    "destination_package": "/Game/Effects/Functions/MF_LightResponse",
    "node_guids": ["<actual-node-guid>"],
    "analysis_id": "<approved-analysis>"
  }
}
```
```json
{
  "toolset_name": "Material",
  "tool_name": "approve_extract_material_function",
  "arguments": {
    "edit_session_id": "<same-session>",
    "material_plan_id": "<approved-matching-material-plan>",
    "expected_candidate_fingerprint": "<returned-candidate-fingerprint>",
    "confirmed_node_guids": ["<exact-resolved-selection-guid>"],
    "analysis_id": "<approved-analysis>"
  }
}
```
Schema is registered on the existing Material toolset. Keep call_tool and all project/session gates.
Source/candidate/evidence edits invalidate approval. Missing gate means refuse; it never authorizes a simpler bypass.
Supported surface-render comparison currently uses native sphere thumbnails; other domains/rendering contexts report explicit limitations. Art approval and CPU/GPU profiling are separate.

## Supported scope

Exact initial copy adapters: Constant1/2/3/4, TextureCoordinate, Add/Subtract/Multiply/Divide and ComponentMask. ScalarParameter/VectorParameter stay in the source and cross through Function Inputs; names, defaults and instance ownership are preserved. Stable input/output order and meaningful labels reuse the existing left-to-right layout gate.
Limits:512 aggregate source/dependency expressions,64 unique base functions,128 selected nodes and128 inputs/node. Resolved base function graphs receive bounded reference/local-cycle checks; instance/layer reference kinds refuse explicitly. Unsupported nodes/types, Custom HLSL anywhere in source/dependencies, graph cycles/references, ambiguous comment selection, identity/path collision, stale source/candidate/evidence and multi-file package saves refuse explicitly. Nothing is silently dropped.
The fixed native sphere comparison is scoped to the current editor platform; it does not prove temporal equivalence, all cameras, other domains, mobile, art or performance.

## Save and recovery

Two files are NOT an atomic transaction. Saved/VFXForge/ExtractionJournals/<journal_id> retains baseline/payload hashes and write-ahead state. Function is published before Material. Failures report actual memory_recovered, disk_recovered and recovery diagnostics. Hashes detect conflicts, not a security signature or a power-loss guarantee.
Windows/local-project disk adapter only: reparse and uninspectable ancestors refuse. A project-wide cooperative OS lease serializes Forge extraction writers, not every native/editor/external writer.
Inspect with inspect_material_function_extraction using journal_id, not an arbitrary directory. It reads package/state/current hashes without loading affected packages.
recover_material_function_extraction accepts only pending prepared/publishing/recovering states, not a completed published extraction. Require approved Knowledge plus an approved matching MaterialAnalysis recovery plan. Confirm exact inspected package/state/current hash fields and confirm_restore_baseline=true. Empty current hash means absent file.
Both packages must be unloaded. Restart only an owned/approved Editor and recover before opening assets. Do not force writes under loaded packages or overwrite external changes. Recovery rechecks the confirmation under the write lease and refuses invalid backups, stale bytes or unavailable gates.
After recovery, inspect again and independently reopen source. Retain journals/backups for diagnosis; tool success is not a reason to delete them.

Registered-schema examples; replace every token with actual returned values:
```json
{"toolset_name":"Material","tool_name":"commit_material_edit","arguments":{"edit_session_id":"<same-session>","save_asset":true,"material_plan_id":"<same-approved-plan>","analysis_id":"<approved-analysis>"}}
```
```json
{"toolset_name":"Material","tool_name":"inspect_material_function_extraction","arguments":{"journal_id":"<exact-32-digit-guid>"}}
```
```json
{"toolset_name":"Material","tool_name":"recover_material_function_extraction","arguments":{"journal_id":"<inspected-guid>","material_plan_id":"<approved-source-recovery-plan>","confirm_restore_baseline":true,"expected_material_package":"<inspected-material_package>","expected_function_package":"<inspected-function_package>","expected_state":"<inspected-pending-state>","expected_current_material_hash":"<inspected-current_material_hash>","expected_current_function_hash":"<inspected-current_function_hash-or-empty>","analysis_id":"<approved-analysis>"}}
```

