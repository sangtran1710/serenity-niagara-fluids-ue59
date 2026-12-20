> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Material Phase 1 Verification Report

**Date:** 2026-10-08  
**Task ID:** `FORGE-MATERIAL-PHASE1-REPAIR-01`  
**Target:** Unreal Engine 5.8.3 (`ExampleProject`)  
**Baseline Snapshot:** `Saved/ForgeCoordination/MaterialPhase1Baseline_20261008` (50 files preserved)  
**Status:** `build_and_automation_verified` (lead execution below; no external batch/visual/performance claim)

### Lead execution — 2026-10-08

After user-confirmed closure, CIM confirmed no UnrealEditor/UnrealEditor-Cmd process. UE 5.8.3 CL 58210709 full Editor build succeeded (exit 0, 27 actions, UBA 23.60s, total 26.79s). Log: `Saved/Logs/ForgeMaterialBuild_20261008_Lead01.log`.

Target export: `Saved/Automation/ForgeMaterialTargets_20261008_Lead01/index.json`. All ten `VFXForge.Material.Phase1` tests passed with zero test errors/warnings. Combined run also included MaterialInstance.ParameterDiscovery (passed with one expected missing-object warning). Combined duration 1.605890s; process exit 0, failed/notRun/inProcess all zero. The first target launch used `-log=` rather than `-abslog=`; no log was found at the requested path. Retained JSON entries are the target evidence, not a fabricated logfile.

Focused regression export: `Saved/Automation/ForgeMaterialRegression_20261008_Lead01/index.json`; log: `Saved/Logs/ForgeMaterialRegression_20261008_Lead01.log`. 21/21 passed (18 clean, 3 warning-bearing), duration 1.176132s, exit 0, zero test errors. Four warning events are expected missing-object lookups in existing refusal tests (DoesNotExist, NoSuchFunction and two M_ElectricRing lookups). Startup/SDK/engine log warnings are not asserted absent.

The source-authoring history below remains provenance, not the current execution status. Registry-based automation passed; external HTTP batch authoring, rendered appearance and performance remain unverified.

### Codex independent review / execution gate

After the bounded Antigravity repair, Codex corrected two JSON duplication arguments (pass shared pointers, not dereferenced objects), two misnamed test-session references, and missing positive dimensions for aggregate-limit test comments. Codex also removed an unused schema helper and added success-path graph/dirty preservation checks plus staging-time logging. These corrections still require compiler and automation verification.

Full build was not started: UE 5.8.3 PID 19424 is still running the exact target project, as verified by its command line and live VFX Forge session. A graceful CloseMainWindow request did not end that process. Its log includes an autosaved Material, so no forced close, discard, or automatic save was attempted. User was asked to save and close the editor.

Protected evidence rechecked after source changes: all five SHA-256 values match the fresh baseline in MaterialImplementationPlan.md; Content file count remains 4672. This is not a claim that every Content byte was hashed. Ten new automation tests are authored, not executed. No live external batch or visual quality PASS is claimed.

Cursor's independent preflight completed on 2026-10-08: `Saved/ForgeCoordination/CursorMaterialPhase1Preflight_20261008.md`. It found no concrete source blocker in the bounded JSON ownership, atomic append, budget compatibility, registry/schema and test API checks. Native worker exit 0 and completion queue acceptance were logged. This adds source-review evidence only; compiler, automation and external execution remain pending.

---

## 1. Scope & Implementation Summary

The `FORGE-MATERIAL-PHASE1-REPAIR-01` source candidate implements atomic batch material graph staging, plan budget aliasing, and test infrastructure repairs; milestone acceptance still requires execution:

1. **Schema Discovery & Item Definition:**
   - Deep-cloned single-operation schemas (`StageAddSchema`, `StageConnectSchema`, `StageOutputSchema`, `StageCommentSchema`) into batch item schemas.
   - Stripped `edit_session_id` from item properties and required fields while retaining all property descriptions, types, and array bounds (`maxItems: 128, 256, 32, 32`).
   - Shared schemas are untouched.

2. **Scoped Strict JSON Validation:**
   - Implemented `ReadStrictBatchString`, `ReadStrictBatchInt32`, and `ReadStrictBatchObject` for new batch parsing.
   - Validates actual `EJson::String` and `EJson::Number` types without coercion.
   - Validates finite, integral int32 bounds before casting (`editor_x`, `editor_y`, `output_index`, `size_x`, `size_y`).
   - Comments strictly validate optional `color` (`r, g, b` required finite numbers, `a` optional finite number, unknown fields rejected) and `font_size` (positive integral int32), rejecting invalid types with `INVALID_ARGUMENT`.

3. **Plan Budget Alias Strict Type Enforcement:**
   - Implemented `ReadStrictBudgetInt` in `FVFXForgeMaterialPlanStore`.
   - Requires actual `EJson::Number` for `max_staged_operations` and `instruction_budget`.
   - Accepts finite integral numbers including `120.0`; strictly rejects strings (e.g. `'120'`) and booleans (`true`).
   - Legacy `instruction_budget` retained and marked deprecated; dual matching values accepted, conflicts rejected with `BUDGET_FIELD_CONFLICT`.
   - Preserves `ElectricRadialRing2D` recipe cap at 120.

4. **Accurate Error Diagnostics:**
   - For `UNRESOLVED_SOURCE_REF` and `INVALID_OUTPUT_INDEX` failures during connection validation, `ref` reports `SourceRef` (fixing misleading `TargetRef` diagnostics).
   - Exact engine error codes asserted: `INVALID_TARGET_INPUT`, `UNRESOLVED_SOURCE_REF`, `CYCLE_DETECTED`, `INVALID_OUTPUT_INDEX`.

5. **Test Architecture & Coverage:**
   - All tool invocations routed through public `Registry.ExecuteTool(TEXT("Material"), ...)` (no private access, resolving C2248).
   - Scoped test validator fixture approves `test-analysis:phase1`.
   - Separate Knowledge Gate refusal test binds the real `FVFXForgeKnowledgeGateway::ValidateApprovedAnalysis` delegate via `Registry.SetKnowledgeGateValidator`.
   - Large buffer payload test uses `FString::ChrN(550 * 1024, TEXT('A'))`; a second authored fixture uses 200 * 1024 (204,800) Hiragana characters (`\u3042`). Both target the canonical reserialized JSON payload limit. Tests are unexecuted; rejection alone would not distinguish a three-byte UTF-8 encoding from a serializer emitting six-byte Unicode escapes.
   - Updated `ExpectedTools` in `Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialWorkflowBugFixTests.cpp` with `stage_batch_material_graph`.
   - Plan representation uses exact spelling `camera_facing_plane`.
   - Transient commit fixture uses `Constant` (`{ "value": 1.0 }`) wired to `BaseColor`, executed through `Registry.ExecuteTool(TEXT("Material"), TEXT("commit_material_edit"), ...)` with `save_asset: false`.
   - Failclosed verification guards on all test prerequisites.

---

## 2. Changed Files

| File Path | Description of Change |
| :--- | :--- |
| [`Plugins/VFXForge/Source/VFXForge/Public/VFXForgeMaterialEditSessionStore.h`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Public/VFXForgeMaterialEditSessionStore.h) | Declared atomic `AddOperations` batch appending method. |
| [`Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialEditSessionStore.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialEditSessionStore.cpp) | Implemented atomic `AddOperations` validating aggregate 1024 limit before append. |
| [`Plugins/VFXForge/Source/VFXForge/Public/VFXForgeMaterialEditValidator.h`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Public/VFXForgeMaterialEditValidator.h) | Added optional `bRequireMaterialOutput = true` parameter to `Validate`. |
| [`Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialEditValidator.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialEditValidator.cpp) | Wrapped `ValidateMaterialOutputConnections` check with `if (bRequireMaterialOutput)`. |
| [`Plugins/VFXForge/Source/VFXForge/Public/VFXForgeMaterialToolset.h`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Public/VFXForgeMaterialToolset.h) | Declared `StageBatchMaterialGraph` tool handler. |
| [`Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialToolset.cpp) | Implemented `StageBatchMaterialGraph`, deep-cloned item schemas, strict JSON helpers, comment color/font validation, and SourceRef diagnostic reporting. |
| [`Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialPlanStore.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialPlanStore.cpp) | Implemented `ReadStrictBudgetInt` for `max_staged_operations` and `instruction_budget`, conflict handling (`BUDGET_FIELD_CONFLICT`), and dual serialization in `ToJson`. |
| [`Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialAnalysisToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialAnalysisToolset.cpp) | Updated `PlanSchema` with `max_staged_operations` property and marked `instruction_budget` as deprecated. |
| [`Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialWorkflowBugFixTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialWorkflowBugFixTests.cpp) | Added `stage_batch_material_graph` to `ExpectedTools` registry set. |
| [`Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialPhase1Tests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialPhase1Tests.cpp) | Added 10 automation tests covering all milestone criteria via public registry and failclosed assertions. |
| [`Plugins/VFXForge/Docs/MaterialCapabilityAudit.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/MaterialCapabilityAudit.md) | Source-cited audit of Material Graph inspection, staging, and validation architecture. |
| [`Plugins/VFXForge/Docs/MaterialPhase1Verification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/MaterialPhase1Verification.md) | Verification and handoff report for Phase 1 milestone. |

---

## 3. Automation Test Suite Breakdown

All tests run on owned in-memory `UMaterial` fixtures and execute on the Unreal Game Thread:

1. **`VFXForge.Material.Phase1.Valid50NodeGraph`:**
   - 50 expressions, 49 connections in a single batch.
   - Proves intra-batch alias resolution, incomplete output allowance during staging, and staged operation accounting ($99$ operations).
2. **`VFXForge.Material.Phase1.LastBadPinRejectionAndPreservation`:**
   - Pre-populates session with 2 distinct operations (1 expression, 1 comment).
   - Candidate batch of 50 nodes where the 50th connection targets invalid pin `InvalidNonexistentPinXYZ`.
   - Asserts atomic refusal: returns `INVALID_TARGET_INPUT`, identifies array `connections`, item index $48$, pin `InvalidNonexistentPinXYZ`, ref `alias:candidate_49`.
   - Confirms prior session operations ($2$ operations), exact serialized JSON, baseline fingerprint, package dirty state, and material graph fingerprint remain identical.
3. **`VFXForge.Material.Phase1.DeepCopyIsolation`:**
   - Mutates caller's input JSON properties and comment color objects after staging succeeds.
   - Asserts stored session properties remain isolated and unmodified.
4. **`VFXForge.Material.Phase1.TopologyValidation`:**
   - Unknown alias connection $\to$ `UNRESOLVED_SOURCE_REF` with `ref` reporting `SourceRef`.
   - Cycle detection $\to$ `CYCLE_DETECTED`.
   - Bad expression properties $\to$ `INVALID_EXPRESSION_PROPERTIES`.
   - Invalid output index $\to$ `INVALID_OUTPUT_INDEX` with `ref` reporting `SourceRef`.
   - Duplicate node alias $\to$ `DUPLICATE_NODE_ALIAS`.
   - Strict comment validation: non-object color, string channel, negative/non-integral font size rejected with `INVALID_ARGUMENT`.
5. **`VFXForge.Material.Phase1.CapsAndPayload`:**
   - Rejects $>128$ expressions (`EXPRESSION_LIMIT_EXCEEDED`).
   - Rejects $>256$ connections (`CONNECTION_LIMIT_EXCEEDED`).
   - Rejects $>32$ material outputs (`MATERIAL_OUTPUT_LIMIT_EXCEEDED`).
   - Rejects $>32$ comments (`COMMENT_LIMIT_EXCEEDED`).
   - Rejects ASCII buffer $>512\text{ KiB}$ via `FString::ChrN` (`PAYLOAD_SIZE_LIMIT_EXCEEDED`).
   - Rejects a payload containing 204800 Hiragana characters after canonical JSON serialization. JSON escaping may expand those characters, so rejection alone does not prove a specific three-byte-per-character serialization.
6. **`VFXForge.Material.Phase1.HardSessionCap`:**
   - Pre-populates session to 1022 operations.
   - Batch of 2 operations reaches exact 1024 cap and succeeds.
   - Staging 1 additional operation is rejected with `OPERATION_LIMIT_REACHED`.
   - Verifies session remains at exactly 1024 operations; direct `SessionStore.AddOperations` also refuses overflow.
7. **`VFXForge.Material.Phase1.BudgetAlias`:**
   - Verifies default 120 budget on both fields.
   - Verifies finite integral `120.0` accepted, while string `'120'` and bool `true` are rejected for both aliases.
   - Verifies single legacy and single new field matching.
   - Verifies dual equal values accepted, conflicting values rejected (`BUDGET_FIELD_CONFLICT`).
   - Verifies out-of-range ($0$, $2001$) and fractional ($120.5$) rejected.
   - Verifies `ElectricRadialRing2D` caps at 120.
8. **`VFXForge.Material.Phase1.NestedSchemaDiscovery`:**
   - Inspects `stage_batch_material_graph` input schema via `Registry.DescribeToolset`.
   - Asserts array item schemas omit `edit_session_id` from properties and required fields while retaining item properties, required fields, and `maxItems`.
9. **`VFXForge.Material.Phase1.KnowledgeGateRefusal`:**
   - Registers `Material` toolset with `FVFXForgeToolRegistry`.
   - Binds real `FVFXForgeKnowledgeGateway::ValidateApprovedAnalysis` delegate.
   - Verifies `stage_batch_material_graph` is refused without `analysis_id` returning `KNOWLEDGE_GATE_REQUIRED`.
10. **`VFXForge.Material.Phase1.TransientCommitReadback`:**
    - Exercises full commit pipeline through `Registry.ExecuteTool(TEXT("Material"), TEXT("commit_material_edit"), ...)` using an approved `GenericMaterial` plan (`camera_facing_plane`).
    - Staged batch drives `BaseColor` using `Constant` (`{ "value": 1.0 }`).
    - Asserts commit succeeds with `save_asset = false`.
    - Reads back `UMaterial` to verify presence of `MaterialExpressionConstant` and wired `BaseColor`.

---

## 4. Execution Commands for Verification

Once source review is complete and build execution is authorized:

```bat
:: 1. Compile Editor Binaries for VFXForge
"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" ExampleProjectEditor Win64 Development "D:\01_Work_Projects\ExampleProject\ExampleProject.uproject" -WaitMutex

:: 2. Run Phase 1 Material Automation Tests via Editor Commandlet
"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\01_Work_Projects\ExampleProject\ExampleProject.uproject" /Engine/Maps/Entry -d3d12 -RenderOffScreen -Unattended -NoSplash -NoSound -NoP4 -ExecCmds="Automation RunTests VFXForge.Material.Phase1" -TestExit="Automation Test Queue Empty" -ReportExportPath="D:\01_Work_Projects\ExampleProject\Saved\Automation\ForgeMaterialPhase1_20261008" -log="D:\01_Work_Projects\ExampleProject\Saved\Logs\ForgeMaterialPhase1_20261008.log"
```

---

## 5. Residual Risks & Non-Claims

1. **Shader Type System:** Staging validates pin existence, pin names, and expression classes. It does not perform full HLSL compiler type deduction (e.g. `Float2` into `Float3`). Type unification conflicts are caught at the commit compile boundary.
2. **Substrate / Strata Graphs:** Targets standard root material properties defined in `FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable`. Substrate slab multi-layer operators are outside Phase 1 scope.
3. **Execution State:** In accordance with the prompt's bounded directive, zero compiler builds, editor executions, or asset saves were run during this source authoring phase. All tests are authored to run in transient memory fixtures.
