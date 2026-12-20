> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Mandatory Material layout gate

User-approved scope: research Epic Niagara Examples and enforce readable layout
for newly authored and edited Material graphs through Forge. Codex leads;
Antigravity implements using Flash 3.8 High. State: research complete,
bounded source design under review; no build/runtime PASS yet.

## Observed project evidence

Read-only live UE 5.8.3 inspection on 2026-10-08: project
`D:/01_Work_Projects/ExampleProject`, PID62208,
server `309E7EB2409A88B56686C2AC348D0BFC`.
Full paged graph exports and audit results retained at
`Saved/ForgeCoordination/MaterialLayoutEpicEvidence_20261008.json`.
These are serialized graph observations, not screenshots of Slate nodes.

| Master Material | Nodes | Comments | Named reroute declarations |
| --- | ---: | ---: | ---: |
| M_BasicSprite | 15 | 0 | 0 |
| M_Energy | 16 | 0 | 1 |
| M_Ribbon_Arc | 100 | 2 | 11 |
| M_SmokeAndFire_Sprites | 225 | 16 | 11 |

SmokeAndFire groups include Normal, Opacity, Emissive, Base Color, Particle
Data and Texture Data. Observed comment font size is 18. Named reroutes
carry functional names such as Particle Color, Particle Alpha, Opacity,
Noise and WPO; parameter groups separate numbered authoring controls.
Simple materials have no comment boxes; therefore blanket comment coverage
is not an Epic-derived requirement. SmokeAndFire has duplicated comment GUIDs;
inspect handles must not silently bind to the wrong object.

The existing estimated audit reports overlap pairs even on these Epic
assets (3/1/9/68 respectively). This does not prove actual on-screen
overlap: node sizes are estimated and wires are straight-line approximations.
No reference asset was edited or automatically cleaned.

## Implementation decision under review

Reuse `FVFXForgeMaterialLayout`, `audit_material_layout` and
`stage_arrange_material_graph`; do not add a competing layout subsystem.
Enforce completion inside the actual graph commit transaction, on the
fully applied candidate including newly added nodes, before save. An agent
instruction alone cannot ensure every client follows the workflow.

- Preserve graph topology, input/output identities, defaults, parameter names,
  GUIDs and named-reroute bindings. Cleanup may move nodes and resize comments;
  preview collapse is editor presentation only and must be rollback-safe.
- Preserve semantic comment titles and grouping intent. Do not create vague
  automatic groups, insert/delete reroutes or delete disconnected nodes under
  the guise of cosmetic cleanup.
- Give layout audit/arrangement evidence and explicit estimated-measurement
  limits in the commit result. Wire crossings and unboxed nodes are review
  warnings, not blanket refusal criteria.
- Refuse unsafe/ambiguous arrangement and restore every pre-existing layout
  field changed by automatic cleanup, as well as the requested graph edit.
- Material Instance value-only edits do not create a node graph and should
  not rearrange the shared parent Material.
- This gate applies to Forge graph authoring paths; it cannot compel edits
  performed directly in Unreal UI or through an unrelated integration.

## Verification requirements

Unsaved owned fixtures: piled-up new graph, existing graph edit, semantic
invariance across cleanup, no-op/idempotency, sparse comments, refusal and
rollback. Check legacy layout tests without removing their diagnostic
assertions; their deliberately messy fixture must be constructed without
using the now-enforced production commit to bypass the gate.
Build and focused automation after safe closure of the human Editor.
Existing asset-probe combined-render crash remains a separate unresolved
issue; this layout feature must not silently mask it.

Baseline source snapshots:
`Saved/ForgeCoordination/MaterialLayoutGateBaseline_20261008/`.
Challenge handoff: `0c2ae5eaf107`; collect same handoff, do not duplicate.
No production asset writes, Computer Use or forced Editor shutdown.

## Accepted bounded source implementation

Challenge collected and reviewed. Implementation handoff `d75df59bd86b`
assigned to Antigravity Flash 3.8 High; completion must queue a real callback
with receipt for Codex review. HTTP feature work is deferred by this priority.

Every graph commit audits the fully applied candidate. Content-changing
operations trigger the existing arranger; layout-only commits with no
estimated node/comment overlap preserve deliberate positions. Any overlap
also triggers arrangement. Unaddressable/ambiguous handles or residual
estimated overlap refuse the commit and roll back before save. This is a
gate against estimated geometric conflicts, not a pixel-perfect certificate.
Wire direction, crossings and unboxed nodes remain review warnings.
Success reports include before/after audit and manual-review requirement.
Snapshot all automatically moved layout fields with FindOrAdd so earlier
staged-operation undo keeps the true pre-commit baseline.

No new semantic hashing framework, graph node deletion, reroute insertion,
automatic generic comment creation or Material Instance parent rearrangement.
Existing root output node placement is outside the current arranger and must
be disclosed. Source candidate requires independent review and compiler/tests.

## Adjudicated Implementation Details (Implemented 2026-10-08)

1. **Transaction Lifecycle Integration**:
   The mandatory layout gate runs directly in `FVFXForgeMaterialEditCommitter::Commit`
   after applying all staged operations (expressions, comments, properties, pin/output connections)
   within `FScopedTransaction`, immediately before `Material->PostEditChange()`, compile completion
   verification, and package saving.

2. **Trigger Policy & Decision Matrix**:
   - `mandatory_arrange_on_graph_edit`: Triggered whenever any non-layout staged operation
     is committed (`AddExpression`, `ConnectExpressions`, `ConnectMaterialOutput`, `DeleteExpression`,
     `DisconnectInput`, `SetExpressionProperties`, `SetMaterialProperties`).
   - `mandatory_arrange_on_overlap_conflict`: Triggered when layout-only operations
     (`MoveExpression`, `AddComment`) exhibit estimated node overlaps (`overlapping_node_pairs > 0`)
     or non-nested comment overlaps (`overlapping_comment_pairs > 0`).
   - `preserve_explicit_layout`: Preserved when a layout-only session is free of overlap conflicts.

3. **Handle Addressability & Fail-Closed Pre-Save Refusal**:
   Before applying automatic moves from `ComputeArrangement(bCollapsePreviews=true)`, all handles
   are validated to ensure they start with `material-expression:`, are not duplicated
   (`CollectDuplicateHandles`), and resolve to unique expressions/comments. Any unaddressable or
   ambiguous handle triggers immediate rollback, transaction cancellation, package dirty flag
   restoration, and returns `false` with `LAYOUT_AMBIGUOUS_HANDLE`.

4. **Rollback & Package Dirty State Safety**:
   - Initial package dirty state (`bInitiallyDirty`) is recorded before changes and restored on any
     layout gate or post-gate rollback path via `Package->SetDirtyFlag(bInitiallyDirty)`.
   - Automatic moves snapshot existing nodes and comments into `Undo.Positions`, `Undo.Collapsed`,
     and `Undo.CommentSizes` via `FindOrAdd` so earlier staged operation baseline coordinates survive.
   - Newly added nodes are removed and garbage collected by standard `Rollback`.

5. **Result Structure & Disclosures**:
   Every commit result (success and failure) attaches the mandatory `layout_gate` object:
   - `policy`: Policy string (`mandatory_arrange_on_graph_edit`, `mandatory_arrange_on_overlap_conflict`, `preserve_explicit_layout`).
   - `applied`: Boolean flag indicating whether `ComputeArrangement` was executed.
   - `before_audit` & `after_audit`: Detailed audit reports.
   - `estimated_measurement`: Explicit disclosure that node sizes are estimated and straight-line wire checks are heuristic.
   - `root_output_placement`: Explicit disclosure that root Material output node positioning is outside layout gate scope.
   - `manual_review_required`: True whenever non-zero wire crossings, backward wires, or unboxed nodes remain.

6. **Tool Descriptions & Client Guidance**:
   Updated tool descriptions for `commit_material_edit`, `audit_material_layout`, and `stage_arrange_material_graph`
   in `VFXForgeMaterialToolset.cpp`, instructing clients to inspect `layout_gate` and review semantic groupings
   against reference evidence (`Saved/ForgeCoordination/MaterialLayoutEpicEvidence_20261008.json`).

