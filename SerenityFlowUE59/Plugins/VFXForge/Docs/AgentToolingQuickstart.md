# Agent Tooling Quickstart

This guide addresses mistakes observed during agent authoring. It is not a guarantee of crash-free operation, visual quality, or GPU performance. The live `describe_toolset` response is authoritative for names, required fields, and supported scope.

## Connect, discover, then call

1. With the stdio gateway, call `list_sessions` and verify the selected `project_dir` before mutation. Use `select_session` when necessary. Direct HTTP clients instead complete the MCP initialize/initialized handshake and retain their session header.
2. Call `list_toolsets`, then `describe_toolset` for the relevant toolset. Do not guess input names or omit required fields.
3. Call a child tool using the wrapper below. Root discovery/session calls are not child calls.

```json
{
  "jsonrpc": "2.0",
  "id": 10,
  "method": "tools/call",
  "params": {
    "name": "call_tool",
    "arguments": {
      "toolset_name": "Python",
      "tool_name": "execute_python",
      "arguments": {
        "analysis_id": "<valid Knowledge analysis_id>",
        "script": "print('read-only example')"
      }
    }
  }
}
```

The placeholders above are not executable IDs. For an MCP connector, pass the inner wrapper arguments to its `call_tool`; do not send a raw JSON-RPC envelope as a tool argument.

`Unsupported Forge meta-tool` means the root tool name is wrong. Discover the owning toolset and use `call_tool`; do not keep retrying the direct child name. The updated server preserves JSON-RPC error `-32602` and adds `error.data.code=UNSUPPORTED_META_TOOL`. It does not automatically dispatch a refused child call.

## Material mutations: two separate gates

The Knowledge `analysis_id` authorizes the general gated tool workflow. It is not a MaterialAnalysis `plan_id`.

For Python material mutation:

1. Describe `MaterialAnalysis`; create a plan with `create_material_plan`, using a recipe and visual/representation choices that fit the task. `GenericMaterial` is an available recipe, not permission to skip visual analysis.
2. Approve that plan with `approve_material_plan` under the existing approval workflow.
3. Include the exact returned approved ID in the script:

```python
# VFXForgeMaterialPlanId: <approved-plan-id>
```

4. Call `Python.execute_python` through `call_tool`, supplying the separately required Knowledge `analysis_id`.

`MATERIAL_PLAN_REQUIRED` requires the missing plan/marker workflow, not disabling validation. `MATERIAL_PLAN_NOT_APPROVED` means the referenced plan is missing or unapproved. See [MaterialAnalysisGate](MaterialAnalysisGate.md) for the complete contract.

Custom HLSL remains disabled by default. Enabling it requires a human settings decision and an approved `custom_hlsl` plan. Native nodes avoid that specific gate; they do not guarantee a cheap shader, safe graph, or correct art. Do not use Python as a shortcut around structured material editing and graph review.

## Unreal Python: avoid API guesses

Prefer the editor actor subsystem for actor enumeration:

```python
actor_subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
actors = actor_subsystem.get_all_level_actors()
```

For a PostProcessVolume, Python uses `unbound`, not the guessed `b_unbound` spelling. Inspect the installed type before writing properties. Do not change an arbitrary volume simply because actor enumeration found it.

Always name rotation arguments:

```python
rotation = unreal.Rotator(pitch=-20.0, yaw=90.0, roll=0.0)
```

Do not copy C++ positional ordering into Python. Epic's [Python Rotator reference for 5.1](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/Rotator?application_version=5.1) lists `(roll, pitch, yaw)`, not the `(pitch, yaw, roll)` ordering suggested in the feedback. This guide does not claim a live 5.8 positional-constructor verification; keyword arguments make that assumption unnecessary. Consult the installed Python type and [EditorActorSubsystem](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/EditorActorSubsystem) / [PostProcessVolume](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/PostProcessVolume) references when APIs differ.

## Evidence, not blanket assurances

### Material graph layout without screenshot storage

This is reusable graph tooling for future effects, not a per-Material recipe. Organization derives from dependencies, pins, shared consumers, existing comment membership and estimated geometry, not asset names or a hardcoded effect family. Use the same cleanup workflow for new and edited Materials within its supported limits; the named assets in verification are fixtures, not special cases or a whitelist.

For a simple request such as "clean graph", "organize graph", "xếp graph" or "dọn graph", the default is `stage_clean_material_graph` in a fresh edit session, followed by validation and commit through the existing approved Material plan. No per-node coordinates or spacing arguments are necessary. The planner retains original shader nodes/values, preserves unambiguous authored comment membership, groups remaining dependencies into bounded branch blocks, introduces transparent named signals across blocks, and reserves a Material-root output area. Sessions are locked against mixed edits. If the new tool is absent, the running editor has not loaded the new build: report this rather than substituting Python or the legacy arranger.

The horizontal preset orders dependency groups left-to-right and puts the Material output on the far right. Parallel branches may stack; mutually dependent existing groups stay together rather than having their membership rewritten. Generated labels contain no tool branding or internal sequence/output-index codes: source/pin captions are used, with readable suffixes only to resolve collisions. Exact recognizable labels from the older preset are migrated transactionally; authored names are preserved. `cleanup_plan.policy=horizontal_organization_v2` identifies this candidate. Consult the verification status below: the same tool name can still be served by an older loaded DLL.

Check `cleanup_plan.predicted_audit.organization_checks_passed` before commit and `layout_gate.cleanup_audit.organization_checks_passed`, `original_connections_preserved`, and `original_values_preserved` after commit. These checks are independent of compilation. Unsupported graphs refuse without partial staging; do not bypass a refusal or retry unchanged inputs indefinitely. Existing experimental nodes are retained. Generated captions describe actual nodes, not an inferred shader function. Local crossing counts remain explicit diagnostics; the preset does not certify artistic judgment or exact Slate pixel geometry. See [MaterialGraphCleanupVerification](MaterialGraphCleanupVerification.md) for current build/test status.

The legacy `stage_arrange_material_graph` remains for explicitly position-only requests that prohibit topology changes. It compares bounded numeric placement candidates but does not organize semantic blocks or replace shared long wires. It is not equivalent to the new cleanup workflow.

After shader content authoring, the content commit returns `organization_cleanup_required=true` and `organization_checks_passed=false`. Finish the shader, then run one fresh cleanup session before declaring the task complete. Content save remains allowed during construction; it is not a graph-cleanliness certificate. Project instructions and tool descriptions enforce this workflow for compliant agents; direct external Python/UI edits can still bypass these receipts.

For the legacy position-only path, inspect `arrangement.predicted_audit` before commit and `layout_gate.after_audit` afterwards. Accept only the reported scope when `layout_checks_passed=true` and `wire_measurement_complete=true`. Record compact JSON metrics, not mandatory graph screenshots. If `layout_status=needs_layout_refinement`, report the residual crossings/obstacles/backward wires honestly and refine explicit positions through structured tools. Do not repeatedly call arrangement on unchanged data or report "clean" based on tool success, compilation or the compatibility `clean` field. Comments and named reroutes are optional for position-only arrangement; the cleanup preset deliberately uses them. Deleting unused nodes requires its own authorization.

Legacy arrangement excludes Material root placement/wires and implicit named-reroute links. Its historical evidence is recorded in [MaterialBranchLayoutVerification](MaterialBranchLayoutVerification.md). The newer cleanup preset reserves a root area and checks route bindings; its separate evidence and remaining limits are recorded in [MaterialGraphCleanupVerification](MaterialGraphCleanupVerification.md). Neither path is permission to mark arbitrary graphs artist-approved.

- A successful tool call proves only the reported operation. Compile validity, save validity, appearance over time, and performance require separate evidence.
- Viewport frames and contact sheets support review of the captured view. Motion/luma deltas do not certify that the effect matches its reference.
- `get_material_shader_stats` exposes representative compiled shader statistics for the reported platform; instruction count is not GPU frame time. A reported 91 instructions is one measurement, not a project-wide budget or live revalidation.
- One stable session is useful evidence, not “100% stable.” Record failures and unresolved regressions instead of excluding them.
- Never automatically replay a mutation after an ambiguous timeout. Inspect resulting state first.
# Review closure (slice A, lab candidate)

For Niagara art work, record optional versioned layer ownership in Knowledge analysis before mutation. After current diagnostics and actually viewed temporal/multi-angle renders, submit the existing art review and call `VFXReview.check_vfx_review_ready` before reporting completion. Missing brief/images/runtime/performance must remain explicit; do not translate source/capture success into production readiness.

See [LayerReviewReadiness.md](LayerReviewReadiness.md) for contract schema, read-only closure, camera axes and owner-only warn/enforce policy. This protocol does not authenticate reviewer claims or human approval.

## Material node descriptions

When authoring a Material graph, add a short native node Desc where it helps explain the formula, units, motion, or a shared signal. Describe a meaningful Named Reroute Declaration once at its source. Leave obvious nodes and repeated usages blank. In Forge, pass properties.description on creation or use stage_set_expression_properties for an existing supported node. After commit and cleanup, verify recipe_properties.properties.Desc with inspect_material.

## Reconstruct materials from visual evidence

When the source graph is unavailable, read the silhouette/value mask and motion separately. For a UV vortex, test centered polar angle and radius first. Angle drives rotation, animated radius drives apparent intake, and an independent third noise coordinate changes the streaks without spinning a rigid image. Multiply by a radial mask for the dark eye. These are candidate mechanisms. Use the simplest one that explains the observed motion.

Probe the same material on `/Engine/BasicShapes/Plane.Plane` with `MaterialInstance.capture_material_probe`. If the installed schema supports `sample_time_seconds`, capture two distinct times with the same mesh and size. Reuse the same time for before/after. Inspect both PNGs. If the first probe shows the default checker or preview lighting has not settled, repeat the same time before comparing. If the effect only rotates, inspect the radial motion. If the pattern rotates rigidly, inspect noise evolution. Leave gameplay and GPU cost claims for their own evidence.
