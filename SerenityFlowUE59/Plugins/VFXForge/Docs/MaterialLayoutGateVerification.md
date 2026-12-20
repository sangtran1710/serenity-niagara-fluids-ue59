> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Material Layout Gate Source Verification

## Overview

- **Task Identifier**: `FORGE-MATERIAL-LAYOUT-GATE-SOURCE-20261008` / `FORGE-MATERIAL-CLOSURE-REPAIR-01`
- **Scope**: Mandatory server-side layout gate on `/Game/` `UMaterial` commits through the VFX Forge Material edit committer, and subsequent source test repairs. External editor edits and arbitrary Python graph edits are not covered by this committer's gate.
- **Project Root**: `D:/01_Work_Projects/ExampleProject`
- **Engine Version**: Unreal Engine 5.8.3
- **Status**: `bounded_layout_targets_verified` (All six LayoutGate cases passed in the 14-test target run `Saved/Automation/ForgeMaterialClosureTargets_20261008_Lead02/index.json`. Initial run 7 PASS / 2 FAIL and source repairs are retained as historical evidence. Wider combined rendering regression is a separate open issue; see the execution section below.)
- **Baseline Preserved**: `Saved/ForgeCoordination/MaterialLayoutGateBaseline_20261008/` and `Saved/ForgeCoordination/MaterialClosureRepairBaseline_20261008/`.
- **Reference Evidence**: `Saved/ForgeCoordination/MaterialLayoutEpicEvidence_20261008.json` (Epic NiagaraExamples master materials analysis: `M_BasicSprite`, `M_Energy`, `M_Ribbon_Arc`, `M_SmokeAndFire_Sprites`).

---

## Changed Files

1. **[`VFXForgeMaterialEditCommitter.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialEditCommitter.cpp)**:
   - Added `#include "VFXForgeMaterialLayout.h"`.
   - Captured pre-commit package dirty flag (`bInitiallyDirty = Package->IsDirty()`) before mutations begin.
   - Restored `Package->SetDirtyFlag(bInitiallyDirty)` on all rollback failure paths (`FailExisting`, ambiguous handle rejection, unresolved overlap rejection, compilation failure, empty outputs, and save failure).
   - Integrated mandatory layout gate inside `FScopedTransaction` post-apply (after applying expressions, comments, properties, and connections, but before `PostEditChange()` and compile verification).
   - Evaluated candidate audit via `FVFXForgeMaterialLayout::AuditMaterial(*Material, nullptr)`.
   - Implemented caller move policy:
     - Runs `FVFXForgeMaterialLayout::ComputeArrangement(*Material, Options, LayoutMoves, LayoutReport)` with `bCollapsePreviews = true` if any non-layout staged operation occurred (`AddExpression`, `ConnectExpressions`, `ConnectMaterialOutput`, `DeleteExpression`, `DisconnectInput`, `SetExpressionProperties`, `SetMaterialProperties`) OR if estimated node/comment overlap is present.
     - Preserves caller-specified explicit coordinates if the session consists strictly of layout-only operations (`MoveExpression`, `AddComment`) and is free of overlap conflicts.
   - Validated that **all** `LayoutMoves` handles are uniquely addressable (starts with `material-expression:`, not present in `CollectDuplicateHandles(*Material)`, and resolves to a unique expression/comment). Rejects unaddressable/ambiguous handles pre-save with `LAYOUT_AMBIGUOUS_HANDLE`.
   - Snapshotted existing node positions and preview collapsed states (`Undo.Positions`, `Undo.Collapsed`) and comment bounds (`Undo.Positions`, `Undo.CommentSizes`) using `FindOrAdd` before auto-layout moves, ensuring prior staged operation baselines survive rollback. Newly added nodes remain owned by `Rollback` deletion.
   - Enforced fail-closed post-arrange validation: rejects commits with unresolved estimated overlap pairs (`overlapping_node_pairs > 0` or `overlapping_comment_pairs > 0`) with `LAYOUT_GATE_FAILED`, rolling back transaction and restoring package dirty state.
   - Attached `layout_gate` to successful commits and failures that reach the gate. Early validation failures do not include it; ambiguity refusal includes the before audit but no completed after audit.

2. **[`VFXForgeMaterialToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialToolset.cpp)**:
   - Updated tool descriptions for `commit_material_edit`, `audit_material_layout`, and `stage_arrange_material_graph`.
   - Explicitly instructed all clients to inspect `layout_gate` in commit results, review semantic groups/comments against reference evidence (`NiagaraExamples`), and verify visual graph readability.

3. **[`VFXForgeMaterialLayoutTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialLayoutTests.cpp)**:
   - Adapted existing test fixture to seed the deliberately messy candidate graph directly onto `Fixture.Material` in C++ prior to audit, rather than running through the now-enforced `Commit` (which would automatically clean the graph).
   - Retained all original diagnostic assertions, lane verification, preview collapse assertions, and plan budget validation.

4. **[`VFXForgeMaterialLayoutGateTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialLayoutGateTests.cpp)** *(New Test Suite)*:
   - Implemented 6 automated test scenarios:
     1. `VFXForge.Material.LayoutGate.PileUpOnNewGraph`: Verifies all nodes piled up at `(50, 50)` are automatically arranged, `applied == true`, policy `mandatory_arrange_on_graph_edit`, and post-audit overlaps reduce to 0.
     2. `VFXForge.Material.LayoutGate.ExistingGraphContentEdit`: Verifies adding a new expression (`Sine` wired to existing `Time` to avoid missing input compile error) to an already clean graph triggers mandatory arrangement and preview collapse.
     3. `VFXForge.Material.LayoutGate.LayoutOnlyPositionPreservation`: Verifies a layout-only edit session (`MoveExpression`) with non-overlapping coordinates preserves the exact caller-specified positions (`applied == false`, policy `preserve_explicit_layout`).
     4. `VFXForge.Material.LayoutGate.PreviewsAndCommentRollbackOnFailure`: Verifies that a post-layout shader compile error (`COMMIT_COMPILE_ERRORS`, via valid preflight with un-wired `Sine` wired to `EmissiveColor`) exercises layout gate execution (`layout_gate.applied == true`) followed by full rollback, restoring root outputs, node counts, comment bounds, node positions, and `bCollapsed` preview states while preserving the package dirty flag.
     5. `VFXForge.Material.LayoutGate.AmbiguityLateFailPreSave`: Seeds a fixture with duplicate comment GUIDs; verifies that a valid staged edit triggers pre-save layout handle validation refusal (`LAYOUT_AMBIGUOUS_HANDLE`), rolling back all changes and preserving clean package state.
     6. `VFXForge.Material.LayoutGate.SemanticInvarianceAndIdempotency`: Captures a snapshot after initial commit and checks repeated arrangement preserves the captured state. Connection-presence bitmaps are not native channel masks. Named binding capture is available but this fixture does not exercise named reroutes. This is bounded idempotency evidence, not exhaustive semantic equivalence for arbitrary graphs.

5. **[`MaterialLayoutGatePlan.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/MaterialLayoutGatePlan.md)**:
   - Appended `Adjudicated Implementation Details (Implemented 2026-10-08)` summarizing transaction integration, trigger policies, addressability validation, rollback safety, result schemas, and tool descriptions.

---

## Verification & Test Matrix

| Test Suite / Case | Target Invariant | Expected Behavior |
| :--- | :--- | :--- |
| `PileUpOnNewGraph` | Mandatory arrangement on pile-up | Commit succeeds; `layout_gate.applied = true`; `overlapping_node_pairs` goes from >0 to 0; nodes dispersed. |
| `ExistingGraphContentEdit` | Content edit triggers layout | Non-layout staged op (`AddExpression` with valid `Time` wire) forces arrangement even if initial coords do not overlap. |
| `LayoutOnlyPositionPreservation` | Explicit layout preservation | Move-only session without conflicts keeps exact coordinates; `layout_gate.applied = false`. |
| `PreviewsAndCommentRollbackOnFailure` | Rollback fidelity & dirty state | Post-layout compile error (`COMMIT_COMPILE_ERRORS`) exercises layout (`applied = true`), then restores root output, node count, comment bounds, node coordinates, preview collapse; package remains clean. |
| `AmbiguityLateFailPreSave` | Real ambiguous handle fail-closed | Duplicate GUID in material causes `LAYOUT_AMBIGUOUS_HANDLE`; pre-save rollback destroys new nodes and preserves dirty flag. |
| `SemanticInvarianceAndIdempotency` | Repeat-arrangement invariance | The captured fixture state, coordinates, comment sizes and collapse state match across a repeated arrangement. |
| `Layout.AuditAndArrange` (Legacy) | Existing layout test continuity | Direct seeding allows audit of messy fixture; arrangement pass succeeds through explicit preservation path. |

---

## Invariants & Design Adjudications

1. **No Competing Subsystem**:
   Reuses existing `FVFXForgeMaterialLayout::ComputeArrangement` and `AuditMaterial`. No new layout engines, no external layout dependencies.
2. **Strict Semantic Invariance**:
   Layout gate never creates, deletes, or rewires graph nodes or pin connections. Only `MaterialExpressionEditorX`, `MaterialExpressionEditorY`, `bCollapsed` (for expressions), and `MaterialExpressionEditorX`, `MaterialExpressionEditorY`, `SizeX`, `SizeY` (for comments) are modified.
3. **Fail-Closed Geometry**:
   Only unresolved estimated node overlaps and non-nested comment overlaps trigger refusal (`LAYOUT_GATE_FAILED`). Wire crossings, backward wires, and unboxed nodes are treated as soft review warnings (`manual_review_required = true`), matching Epic's observed production graph complexity in `M_SmokeAndFire_Sprites`.
4. **Transparent Disclosures**:
   - Estimated measurement limitations are reported on gate-bearing results. No pixel-exact Material Editor graph QA is claimed.
   - Root Material output canvas placement is disclosed as unsupported by the layout gate.

## Independent Codex execution — 2026-10-08

- Build succeeded: `Saved/Logs/ForgeMaterialClosureBuild_20261008_Lead04.log`, exit 0. The preceding build caught two incorrect fixture API usages (`Comments` vs native `EditorComments`, and a shared-pointer guard); these were corrected against UE 5.8 headers. Cross-session `Time` wiring now uses the returned persistent handle, not an alias local to the previous session.
- Targets: `Saved/Automation/ForgeMaterialClosureTargets_20261008_Lead02/index.json`, 14 passed / 0 failed / 0 not run, exit 0, engine 2.87963 s. All six LayoutGate cases passed. Two expected warnings: intentionally missing Sine input for rollback and missing asset for refusal.
- Legacy graph tests now distinguish mixed content edits (mandatory arrangement) from an independent layout-only edit (exact caller coordinates preserved). Comment sizing checks follow automatic arrangement instead of asserting pre-arrangement dimensions.
- Mandatory enforcement here covers commits through the Material edit committer. It is not proof that arbitrary external editor/Python asset edits cannot bypass this particular committer.
- No pixel-exact graph-editor screenshot review or final artistic layout acceptance is claimed. Wire crossings and semantic grouping still need review.
- Wider regression remains incomplete: `Saved/Logs/ForgeMaterialClosureRegression_20261008_Lead01.log`, exit 3, same Engine/RenderCore access violation after CommitAndRollback completed. No final report was exported. Do not interpret this as a completed regression PASS.
