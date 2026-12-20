# Blueprint graph edit checkpoints

This is a bounded in-memory authoring contract, not a general Blueprint transaction engine or a production deployment. One schema is shared by UE 5.3.2 and UE 5.8.3. No project or effect names determine capability.

## Supported changes

Discover the `Blueprint` toolset and call its children through `call_tool`:

- `plan_blueprint_graph_edit`: preview 1–32 operations and store a process-local checkpoint. Does not write authored fields, compile or save. Normal asset loading/PostLoad still applies.
- `apply_blueprint_graph_edit`: apply the stored preview after identity, expiry, explicit approval and stale-state checks. No inline operation replacement.
- `rollback_blueprint_graph_edit`: restore the checkpointed fields only if the observed post-apply state still matches. Refuses to overwrite newer observed work.

Only exact native `UBlueprint` assets and locally owned native K2 graphs are supported. Use the exact asset object path and graph path returned by inspection, not package aliases. Node operations address a unique, valid node GUID. The subsequent [scalar declaration extension](BlueprintScalarDeclarations.md) adds class-member declarations under additional leaf-asset/name/default checks; these use exact names and generated variable GUIDs rather than node GUIDs.

| Operation | Arguments | Scope |
|---|---|---|
| `move_node` | `node_id`, integer `x`, integer `y` | Node coordinates only, within ±1,000,000. No automatic comment resizing, routing or production-layout certification. |
| `set_branch_condition` | `node_id`, JSON boolean `value` | Only the unlinked, non-orphaned boolean Condition pin of the exact native Branch node class. No generic pin-type fallback. |
| `declare_scalar_variable` | `variable_name`, `variable_type`, typed JSON `value` | Supported class-member scalar declarations only; no implicit skeleton/full compile or child rename. Read the extension's bounds and refusals. |

The same field may not be edited twice in a batch. Unsupported operations, wrong JSON types and unknown input fields are refused before a checkpoint is issued. Node addition/deletion, connections, signatures, non-scalar/rename/delete variable operations, component construction, arbitrary pin defaults and disk persistence are not part of this contract.

The Branch literal is schema-validated, then written directly to its literal field inside the bounded batch. This intentionally avoids invoking arbitrary pin/schema callbacks in the middle of a checkpoint. Native Blueprint invalidation runs after field postconditions pass. Other node classes and types require separately designed callback/rollback contracts; do not broaden the allowlist casually.

## Workflow

1. Confirm the configured bridge/project is the intended host. Read the asset structure and graph; select exact paths and GUIDs.
2. Call the plan tool with `asset_path`, `graph_path`, `session_id` and `operations`.
3. Review its `changes` (before/after values), identity, `observed_revision` and limits. Explicitly decide whether this exact batch is authorized.
4. Apply using the returned `plan_id`, the same `asset_path`, `graph_path`, `session_id`, and JSON boolean `approved=true`; pass the existing Knowledge `analysis_id` as required by that host.
5. Inspect the changed graph. Compile separately with diagnostics. A successful apply only verifies checkpointed fields, not executable gameplay behavior.
6. If recovery is needed, request rollback with the same ticket and explicit approval while it is still valid. Compile/save/other observed edits can invalidate recovery. Keep a durable backup for work that must survive those boundaries.

Plan payload example (replace all placeholders with discovered identity):

```json
{
  "asset_path": "<exact Blueprint object path>",
  "graph_path": "<exact owned K2 graph path>",
  "session_id": "<caller correlation label>",
  "operations": [
    { "operation": "move_node", "node_id": "<node GUID>", "x": 512, "y": 256 },
    { "operation": "set_branch_condition", "node_id": "<Branch GUID>", "value": false }
  ]
}
```

The caller session label is **correlation, not authentication**. A ticket is not authenticated human consent, an existing Forge workflow-session token or a grant of permissions. The existing Knowledge authoring validator still applies to apply/rollback. These new checkpoint writers fail closed if the registry has no bound validator. Planning is a read tool. Existing legacy Blueprint tools remain available with their existing controls and do not automatically enter this checkpoint mechanism.

## Observation and recovery limits

The observation ticket includes local declaration inventory, stored compile/dirty state and inspection fingerprints of every locally owned graph. It detects changes to the inspected positions/comments, pins/defaults/links, graph inventory and local declarations, including changes outside the selected graph.

It is **not a complete serialized asset snapshot**. It does not certify arbitrary node properties omitted by graph inspection, CDO/component-template property values, inherited state, dependencies, external files, disk hashes, runtime instances or semantic equivalence. Read the receipt's `observation_scope`; never relabel it as full asset state.

Limits: 32 live checkpoints across this process; 32 operations per checkpoint; 64 observed graphs; 8,192 observed graph nodes; bounded declaration inventory must not be truncated. Existing inspection string/pin traversal is not a hard byte/time budget. Reentrant checkpoint planning/apply/rollback is refused while a write is in flight.

Checkpoints expire after five minutes. A successful apply starts a fresh five-minute recovery window. Applied checkpoints retain only weak object references and before/after field values, not complete UObject clones. There is no silent eviction of live tickets. Editor restart, expired/collected objects, identity changes or stale observations require a fresh plan; they can make an old recovery checkpoint unavailable. This is not crash recovery or a durable journal.

Within the batch, field values are checked after writing. Bounded failure restores the checkpointed fields and reports `fields_restored`; failure is never returned as success. Explicit rollback consumes its ticket. Replay is refused. Rollback does not rewind compiler/cache/CDO/runtime/disk state or clear the package dirty flag. It reports `full_asset_state_restored=false`; compilation remains outdated. Unreal suppresses dirty marking on its transient package, so `package_dirty` reports the actual native state rather than a fabricated guarantee.

On stale refusal no checkpoint writes are performed, and the stale checkpoint is discarded. Do not force the old patch or rollback over newer work: inspect again and reconcile explicitly. On `EDIT_ROLLBACK_FAILED`, stop authoring and inspect; do not continue automated retries.

## Validation boundary

Tests use in-memory fixtures in isolated projects. They check preview preservation, registered read/write gate behavior, absent-gate refusal, strict input/approval validation, identity mismatch, replay/expiry, unsupported and duplicate edits, stale observations (including sibling graph changes), linked-pin refusal, exact field recovery and an injected failure after the first batch write.

This does not prove external MCP transport, saved Blueprint roundtrip, PIE/gameplay execution, exhaustive schema/node compatibility, arbitrary multi-step rollback or production graph readability. Earlier UE 5.3 DataChannel and material-rendering release blockers remain unrelated and open. Originals are not deployed or modified by this milestone.

On 2026-10-09, isolated Win64 builds and the exact seven-selector Blueprint/safety partition passed on both engines. UE 5.8.3: final compiling build 293.559 seconds, runtime 55.368 seconds, 7 successes with no test warnings/failures. UE 5.3.2: build 418.499 seconds, runtime 157.529 seconds, 3 successes + 4 successes with warnings, no failures. The new EditPlan selector has one known native warning on UE 5.3 from scanning `/Engine/Transient` while creating an in-memory fixture; its functional assertions pass. No warning/test is suppressed. This timing is the observed incremental-build/runtime environment, not a performance benchmark for the tools.
