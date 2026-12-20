> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Niagara Module Control Architecture & Fix Plan (UE 5.8)

## 1. Executive Summary & Control Scope

This document specifies the architecture, engine export boundaries, group traversal semantics, and verification matrix for module enabled-state control in VFXForge under Unreal Engine 5.8.3 (CL 58210709).

### 1.1 Architecture & Control Scope
- **Tool Added:** `set_niagara_module_enabled`
- **Scope Definition:** Generic indexed stack module enabled-state control API operating on any indexed module function call matching `expected_module_script_path`, verified on transient native module fixtures.
- **Verification Status:** Win64 Development build and five focused automation tests passed on 2026-10-04. Simulation, rendered appearance and Slate refresh remain unverified. See the execution record below.
- **Explicit Exclusions for Phase 1:**
  - Scratch Pad script authoring and HLSL node synthesis (deferred to dedicated phases).
  - Dynamic GPU simulation stage insertion/deletion.
  - Custom Data Interface bindings and object-valued inputs.
  - Automatic module version migration.

---

## 2. Technical Specification: `set_niagara_module_enabled`

### 2.1 Tool Registration & Schema
- **Registered Name:** `set_niagara_module_enabled`
- **Toolset:** `Niagara`
- **Knowledge Gating:** Requires knowledge gate validation (`requires_knowledge_gate: true`), consistent with all graph-mutating structure operations in VFXForge.
- **Input Parameters:**
  - `asset_path` (`string`, required): `/Game/` project path to existing `UNiagaraSystem` asset.
  - `emitter_name` (`string`, required): Emitter handle name or unique name, or `System` for system spawn/update stacks.
  - `stage` (`string`, required): Exact stage label (`ParticleSpawn`, `ParticleUpdate`, `EmitterSpawn`, `EmitterUpdate`, `SystemSpawn`, `SystemUpdate`).
  - `module_index` (`number`, required): Non-negative integer index addressing the module within the stage.
  - `expected_module_script_path` (`string`, required): Asset path of the expected script (e.g., `/Niagara/Modules/Update/Color/ScaleColor.ScaleColor`) to prevent race conditions or stale stack mutations.
  - `enabled` (`boolean`, required): Target enabled state (`true` to enable, `false` to disable). Strict JSON boolean (`EJson::Boolean`) only.
  - `save_asset` (`boolean`, required): Target save policy (`true` to save to disk, `false` for memory-only modification). Strict JSON boolean (`EJson::Boolean`) only.

### 2.2 Output Schema
- `success` (`boolean`): Whether the operation completed successfully.
- `operation` (`string`): `"set_enabled"`.
- `asset_path` (`string`): Path to the target system.
- `emitter_name` (`string`): Display name of the resolved emitter.
- `stage` (`string`): Resolved stack stage.
- `module_index` (`number`): Stack index of the module.
- `module_name` (`string`): Function name of the module node.
- `module_script_path` (`string`): Object path of the module script.
- `enabled` (`boolean`): Resulting enabled state.
- `value_changed` (`boolean`): `true` if the state changed, `false` if the call was an idempotent no-op.
- `compile_status` (`string`): `"compiled"` if mutated, `"not_requested"` if idempotent no-op.
- `saved` (`boolean`): Whether package save was requested and executed.
- `package_dirty` (`boolean`): Dirty state of the package.

---

## 3. Engine API Export Constraints & Traversal Semantics

### 3.1 Export Boundary Audit
- **Exported Writer:**
  `FNiagaraStackGraphUtilities::SetModuleIsEnabled(UNiagaraNodeFunctionCall& FunctionCallNode, bool bIsEnabled)` is exported via `NIAGARAEDITOR_API` at [`NiagaraStackGraphUtilities.h:298`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/ViewModels/Stack/NiagaraStackGraphUtilities.h#L298).
- **Unexported Engine Internals:**
  - `FNiagaraStackGraphUtilities::GetModuleIsEnabled` ([`NiagaraStackGraphUtilities.h:296`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/ViewModels/Stack/NiagaraStackGraphUtilities.h#L296)) lacks `NIAGARAEDITOR_API`.
  - `struct FStackNodeGroup` and `FNiagaraStackGraphUtilities::GetStackNodeGroups` ([`NiagaraStackGraphUtilities.h:77-84`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/ViewModels/Stack/NiagaraStackGraphUtilities.h#L77-L84)) lack `NIAGARAEDITOR_API`. Calling them from an external plugin module causes linker errors (`LNK2019`).
- **Bounded Local Traversal Counterpart:**
  VFXForge implements `CollectModuleGroupNodesLocal` mirroring native `GetGroupNodesRecursive` ([`NiagaraStackGraphUtilities.cpp:809-862`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Private/ViewModels/Stack/NiagaraStackGraphUtilities.cpp#L809-L862)):
  - Resolves `StartNodes` from the preceding module/input parameter-map output.
  - Collects directly attached input nodes and dynamic inputs on non-parameter-map pins.
  - Advances along output links until `EndNode` (`ModuleFunctionCall`).
  - Implements iteration caps (128) to fail-closed on cycles or malformed graphs.
  - Fails closed on cross-group shared writes (`AMBIGUOUS_MODULE_TOPOLOGY`).

### 3.2 Graph Group Mutation Semantics
- Native Niagara module stacks are not isolated nodes; they comprise linked graph groups (including parameter map get/set pins, Rapid Iteration constants, and attached input nodes).
- `FNiagaraStackGraphUtilities::SetModuleIsEnabled`:
  - Walks `GetAllNodesForModule(FunctionCallNode)`.
  - Sets `SetEnabledState(bIsEnabled ? ENodeEnabledState::Enabled : ENodeEnabledState::Disabled, true)` across all nodes in the module group.
  - Marks each affected node with `ModuleNode->MarkNodeRequiresSynchronization(__FUNCTION__, false);` (engine sync flag is `false`).
  - Does not explicitly detach pins. The focused fixture checks dynamic node identity and link counts; this is not proof for every graph topology.

### 3.3 Group-Aware Idempotency & Dirty-Flag Discipline
- An idempotent no-op requires that **all** nodes in the resolved group already match `bEnabled`. If an attached dynamic input or override node is in an inconsistent state (mixed group), the operation does not exit early; it proceeds with mutation to synchronize the entire group to `bEnabled`.
- When all nodes already match `bEnabled`:
  - The tool immediately exits with `value_changed: false` and `compile_status: "not_requested"`.
  - No editor transaction is opened.
  - No graph desynchronization or compilation is triggered.
  - Package dirty state is preserved untouched (`package_dirty` remains unchanged).

### 3.4 Save-After-Validation Sequence & Scoped Rollback
- To prevent irreversible disk mutation, the execution sequence is strictly staged:
  1. Snapshot initial dirty state (`OriginalDirty`) for System and affected script packages.
  2. Snapshot all authored Rapid Iteration constants (including dynamic child aliases).
  3. Execute transactional mutation via `FNiagaraStackGraphUtilities::SetModuleIsEnabled`.
  4. Compile System via `CompileAndMaybeSave(*System, false, ...)` (`save_asset: false`). If compilation fails, rollback and restore snapshots.
  5. Validate post-compile invariants:
     - Verify all nodes in the re-resolved group have `IsNodeEnabled() == bEnabled`.
     - Verify all authored Rapid Iteration constants are preserved byte-for-byte in the parameter stores.
     - If either validation check fails, rollback via `UndoLastEdit`, restore snapshots and dirty flags, and return `VALUE_NOT_PERSISTED`.
  6. Save asset explicitly only after validation passes:
     - If `bSaveAsset == true`, call `UEditorLoadingAndSavingUtils::SavePackages`.
     - If save fails, rollback and restore snapshots, returning `SAVE_FAILED`.

---

## 4. Error Taxonomy

| Error Code | Trigger Condition |
| :--- | :--- |
| `GAME_THREAD_REQUIRED` | Invoked outside the engine Game Thread. |
| `INVALID_ARGUMENT` | Missing required field, malformed path, or non-boolean value passed for `enabled` or `save_asset` (e.g. strings, numbers, nulls). |
| `SOURCE_NOT_PROJECT_ASSET` | `asset_path` does not begin with `/Game/`. |
| `ASSET_NOT_FOUND` | System asset does not exist or fails to load. |
| `EMITTER_NOT_FOUND` | Emitter handle or unique name does not exist in the System. |
| `STAGE_NOT_FOUND` | Requested stage does not exist on the target emitter or system. |
| `MODULE_NOT_FOUND` | `module_index` is out of bounds for the stage. |
| `STACK_GRAPH_INVALID` | Cycle, broken chain, or unresolvable start/end nodes in the module group. |
| `AMBIGUOUS_MODULE_TOPOLOGY` | Module group node contains cross-group shared writes to external nodes. |
| `PRECONDITION_FAILED` | `expected_module_script_path` does not match the script at `module_index`. |
| `COMPILE_PENDING` / `COMPILE_ERRORS` | System compilation timed out or produced compilation errors (automatically rolled back). |
| `VALUE_NOT_PERSISTED` | Group enabled state or authored RI constants failed to persist after compile (automatically rolled back). |
| `SAVE_FAILED` | Saving the package to disk failed (automatically rolled back). |

---

## 5. Verification Matrix

Implemented as candidate automated tests in [`Source/VFXForge/Private/Tests/VFXForgeNiagaraStructureOperationTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeNiagaraStructureOperationTests.cpp):

1. **Registration & Knowledge Gate Test (`VFXForge.Niagara.StructureRegistration`):**
   - Asserts `set_niagara_module_enabled` is registered in the toolset registry.
   - Asserts `requires_knowledge_gate == true`.
2. **Dynamic Override Preservation (`VFXForge.Niagara.StructureModuleEnabled`):**
   - Configures `ScaleColor` (idx 0) with `RandomRangeFloat` and child literals authored on upstream override pins.
   - Records dynamic input node GUID, pin link counts, and child values (`Minimum = 2.0`, `Maximum = 7.0`).
   - Toggles disabled (`enabled: false`), asserting module/dynamic child state and preserving the recorded identity, counts and values.
   - Re-enables (`enabled: true`), asserting all group nodes return to enabled while invariants remain preserved.
3. **Mixed-Group Synchronization:**
   - Forces a mixed state where the dynamic child is disabled while the main module is enabled.
   - Invokes `set_niagara_module_enabled` with `enabled: true`.
   - Asserts `value_changed: true` (not falsely treated as no-op) and confirms the entire group is synchronized to enabled.
4. **Clean Idempotent No-Op:**
   - Invokes no-op on already-disabled module with clean package; asserts `value_changed: false`, `compile_status: "not_requested"`, and package remains clean (`IsDirty() == false`).
5. **Stale Precondition & Strict Type Refusals:**
   - Attempts toggle with mismatched `expected_module_script_path` (asserts `PRECONDITION_FAILED`).
   - Tests string, number and null for `enabled`, and string for `save_asset` (asserts `INVALID_ARGUMENT`).

## 6. Execution record — 2026-10-04

- Engine: UE 5.8.3, CL 58210709; target: ExampleProjectEditor Win64 Development.
- Final build: `Saved/Logs/NativeModuleEnabledRepairBuild.log`, succeeded in 21.24 seconds.
- Final runner: `Saved/Automation/NativeModuleEnabledRepair/index.json`: 5 succeeded, 0 failed, 0 not run; all test entries empty.
- Tests: `StructureModuleEnabled`, `StructureRegistration`, `StructureModuleLifecycle`, `StructureReplaceModule`, `ModuleInputStaticBoolSwitch` under `VFXForge.Niagara`.
- Initial runner (`NativeModuleEnabledValidation`) had 4 pass / 1 fail. The fixture reader could not find children on the function node/RI store because they were on upstream override pins. The repaired reader reads those pins and emits a test error if a value is absent; no expected-value fallback can silently pass.
- Source review also removed extra upstream traversal beyond engine group semantics, narrowed RI name matching, and replaced unconditional rollback-success reports with actual Undo results.
- `L_VFX`, `NS_MagneticCore`, and `NS_Explosion` disk SHA256 values remained unchanged.
- Remaining coverage: authored RI-only roundtrip, dirty-package no-op, exact link endpoint identity, injected compile/save failures, complex shared topology, GPU completion, interactive stack refresh and rendered behavior are not established by this run. Do not label this complete native-module coverage or production readiness.
