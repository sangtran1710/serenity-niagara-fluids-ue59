> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Material branch layout — 2026-10-08

Status: **full build passed; final 13/13 targeted automation passed; live registry/audit/arrange/cancel verified**. Tooling is available for a bounded trial. The CRT prediction still fails strict layout acceptance; this is not certification that the graph is artist-ready.

## Scope

Upgrade the existing `FVFXForgeMaterialLayout` and its existing Material tool contracts. No separate service, image capture, new dependencies, node deletion, connection rewrite, generated comments or named reroutes. No project asset was edited or saved by this task.

Recoverable source baseline: `Saved/ForgeCoordination/MaterialBranchLayoutBaseline_20261008/`. The project is not a Git checkout; unrelated existing changes have not been reset.

## Implementation

- Output-first, iterative upstream traversal gives branches a deterministic ordering independent of old node Y coordinates.
- Reverse distance from each lane's sinks places short branches near their joins. Sources stay before their earliest consumer; smaller nodes are right-aligned within columns.
- Existing comments remain geometric lanes. Comments are not required, and the algorithm does not infer semantic shader labels.
- Compare three bounded candidates: branch packing, deterministic layered/barycentre packing, and existing coordinates with the requested preview collapse. Existing coordinates are eligible only without estimated geometry conflicts.
- Select the lowest heuristic score: `10M*backward + 1M*wire_node_intersections + 100K*independent_crossings + total_wire_length + 0.1*sqrt(bounds_area)`. Weights are explicit heuristics, not calibrated artist ratings. A lower score does not promise every individual metric decreases.
- Refine the selected candidate with deterministic vertical gap/neighbour alignment and atomic row exchanges. Trial positions must retain comment ownership and node separation. Only strictly improving scores are accepted; the independent public audit remeasures the result.
- Refinement is capped at 6 sweeps / 6000 scored trials, and skipped above 250 expressions or 600 visible wires. The receipt discloses trial count, accepted moves, seed/final scores and search-limit status. Exhausting local proposals is not proof of a globally optimal layout; a bounded search may remain incomplete.
- A selected better existing arrangement or a numerically passing candidate is preserved without incremental refinement. This prevents repeated calls from treating an already-arranged graph as a warm start and nudging it further.
- Visible self/multi-node cycles refuse before staging moves, or roll back the mutation transaction in the automatic commit path.
- Stage arrangement rejects unaddressable/duplicate handles before adding any move rather than exporting a misleading partial prediction.

## Numeric acceptance (no images required)

`audit_material_layout` adds:

- `wire_node_intersections`: straight expression-wire segments intersecting unrelated estimated node rectangles.
- `total_wire_length`, `max_wire_length`: graph units, not runtime shader cost.
- `bounds_width`, `bounds_height`, `bounds_area`.
- `cycle_blocked_nodes`: Kahn traversal leftovers, including downstream nodes blocked by a cycle.
- `wire_measurement_complete`: false beyond the 600-expression/600-wire measurement cap.
- `geometry_valid`, `layout_checks_passed`, `layout_status`, `layout_check_policy`, `layout_check_scope`.

Strict expression-layout acceptance requires complete measurement and zero estimated node/comment overlaps, comment-edge protrusions, backward visible wires, independent crossings, wire/node intersections and cycle-blocked nodes. Unboxed nodes are allowed. Long-wire lengths are diagnostics, not pass thresholds. Shared wire endpoints do not count as independent crossings.

`clean` remains a compatibility-only legacy geometry field. A successful commit is separate from layout acceptance. Commit receipts expose `screenshot_required=false`, `layout_checks_passed`, `layout_status` and a numeric review policy. `manual_review_required` is retained for compatibility and does not require a screenshot.

The existing commit hard refusal still covers unresolved estimated overlaps plus the new cycle refusal. A commit may succeed with `needs_layout_refinement`; clients must not call that a completed layout cleanup. Repeating the arranger on an unchanged graph is not a repair strategy.

## Targeted tests

Selector: `VFXForge.Material.BranchLayout` (six cases).

1. `UnequalBranches`: long/short branches without comments; locality, semantics and repeat-placement stability.
2. `SharedSourcesAndOrphans`: shared fan-out, retained experimental node and named-reroute bindings; no node deletion or rewiring.
3. `NumericAcceptance`: a legacy-clean graph with a wire through another node fails the new acceptance checks.
4. `CycleRefusal`: zero proposed moves for a visible cycle.
5. `IncompleteMeasurement`: partial measurement cannot produce acceptance.
6. `RealAssetsReadOnly`: predictions on `M_FlamesCard`, `M_Decal_Glow` and `M_PP_CRT_Anomaly`; verify fingerprint/dirty state unchanged, no predicted overlap and no selected-score regression against eligible candidates. Also checks bounded trial count, non-regression from the refinement seed and agreement between fast scoring and the independently rebuilt audit. Logs disclose residual metrics rather than asserting artistic quality.

Synthetic semantic snapshots explicitly capture pin source, output index and all channel masks, editable expression properties, named declaration bindings and root connections. Presentation positions/preview state are excluded from that semantic signature.

## Earlier verification while UE was open

- Installed engine: UE 5.8.3, CL 58210709. Target: `ExampleProjectEditor`, project `D:/01_Work_Projects/ExampleProject/ExampleProject.uproject`.
- UBT single-file and full builds refused because the user's Editor PID 524 has Live Coding active. No attempt was made to close the user's Editor or bypass the loaded-DLL guard.
- MSVC `/Zs` syntax-only checks using the project's existing UBT response files passed for layout, new tests, edit committer and toolset. These do not link/deploy a DLL or execute tests.
- One syntax correction: renamed a local index conflicting with Unreal's `PI` macro. Compiler invocation corrections (engine-source working directory and multi-source `/Fo` directory) are not runtime defects.
- Syntax-only invocation emitted `/Fo` override/multi-source option warnings; do not describe these as a warning-free UBT build.
- Final layout/test syntax log: `Saved/Logs/ForgeBranchLayoutSyntaxOnly_20261008_Final.log`, exit 0. Integration syntax log: `Saved/Logs/ForgeBranchLayoutIntegrationSyntax_20261008.log`, exit 0. `WITH_DEV_AUTOMATION_TESTS=1` was confirmed in the actual project shared definitions; the new test bodies were parsed, not preprocessed away.
- `Content/VFXTest/Materials/M_PP_CRT_Anomaly.uasset` remained SHA256 `6BD380243921EB6BE33556739DED95229EBE6F959BC331FD43E17A9CF6F85DE2` in the before/after read-only check. Content file count remained 4675; this is not an asset-authoring run.

## Remaining quality boundary

Build, targeted automation, source deployment and live staged prediction are verified below. No asset apply/save was authorized or performed for this verification. Anti may trial the deployed tool later under the user's asset-edit request, but must not label the current CRT prediction clean: 94 independent straight-line crossings remain. Further structure-specific placement or separately authorized rerouting may be required. Re-running the same automatic arrangement is not a remedy.

Prior combined Material rendering/reset regression has an unresolved RenderCore crash documented separately in `MaterialFeedbackClosure_20261008.md`; this layout change does not claim to resolve it.

## Executed after the user closed UE

- Full plugin build/link: `Saved/Logs/ForgeBranchLayoutFullBuild_20261008.log`, 9/9 actions, executor 13.54 s / total 15.22 s, exit 0.
- Initial targeted run: `Saved/Automation/ForgeBranchLayoutTargets_20261008_01/index.json`, 13/13 passed (12 succeeded, 1 succeeded with an expected negative-fixture shader warning), engine total 0.907 s, exit 0.
- The first candidate comparison still predicted CRT 60 wire/node intersections and 119 crossings. Passing safety/regression tests did not establish good arrangement; these measured defects triggered the local refinement repair.
- Vertical-refinement build: `Saved/Logs/ForgeBranchLayoutRefinementBuild_20261008.log`, 5/5 actions, executor 8.94 s / total 10.10 s, exit 0.
- Vertical-refinement run: `Saved/Automation/ForgeBranchLayoutTargets_20261008_02/index.json`, 13/13 passed, exit 0. Read-only CRT prediction: intersections 60 → 0, crossings 119 → 99; total wire length 93,446.74 → 98,043.46 graph units (length increased under the documented weighted objective). Therefore the result remained `needs_layout_refinement`, not a completed cleanup.
- Row-exchange build: `Saved/Logs/ForgeBranchLayoutRowExchangeBuild_20261008.log`, 5/5 actions, executor 12.57 s / total 13.74 s, exit 0. Run `_03` exposed a regression: `LayoutGate.SemanticInvarianceAndIdempotency` failed because two Y coordinates drifted by 1 graph unit on the second arrangement. Assertions were retained; preservation handling was repaired rather than retuning the test.
- Final preservation build: `Saved/Logs/ForgeBranchLayoutPreservationBuild_20261008.log`, 4/4 actions, executor 9.06 s / total 10.17 s, exit 0.
- Final targeted run: `Saved/Automation/ForgeBranchLayoutTargets_20261008_04/index.json`, **12 succeeded + 1 succeeded with expected warning, 0 failed, 0 not run**, engine total **1.887423754 s**, process exit 0. Includes all six branch tests, legacy layout audit/arrange, and six layout-gate tests, including the unchanged semantic/idempotency assertions.
- Final test receipts contain no automation errors. The startup log is not globally error-free: pre-existing Serath/IndustrialFactory Blueprint migration errors appear before the tests. These were not changed by this task. The single test warning is the intentional missing Sine input in `LayoutGate.PreviewsAndCommentRollbackOnFailure`.

### Final read-only predictions

All three retain zero predicted node overlaps and zero backward visible wires, but **none is certified clean** by the strict expression-layout acceptance check.

| Asset | Expressions | Remaining crossings | Wire/node intersections | Total wire length | Width × height | Scored trials |
| --- | ---: | ---: | ---: | ---: | --- | ---: |
| M_FlamesCard | 78 | 21 | 0 | 26,113.37 | 7214 × 1784 | 2290 |
| M_Decal_Glow | 37 | 8 | 0 | 10,851.91 | 2071 × 2502 | 1415 |
| M_PP_CRT_Anomaly | 108 | 94 | 0 | 97,067.19 | 7936 × 2646 | 5541 |

Each refinement reached its 6-sweep bound. These are numeric predictions, not saved arrangements or screenshot-reviewed graph quality.

### Native live bridge check

- Owned hidden/offscreen test runner PID **61900**, verified project `D:/01_Work_Projects/ExampleProject/`, engine 5.8.3 CL 58210709, MCP port 19090, server instance `9065E9D44AA5B95A29CC7F9C2A99702E`.
- `describe_toolset(Material)` exposed the new audit, arrangement and commit descriptions in the deployed DLL.
- Followed the native Knowledge read/create/approve gate, then **begin → stage_arrange → cancel → audit → begin → cancel**. No `commit_material_edit`, Python mutation or save call.
- Staged 108 moves; 0 skipped handles. Public CRT prediction exactly matched the test's numeric result, including `layout_checks_passed=false`, `wire_measurement_complete=true` and `refinement_status=bounded_search_limit_reached`.
- Actual current asset → prediction: wire/node intersections **62 → 0**, independent crossings **113 → 94**, length **96,330.52 → 97,067.19**, bounds **8226 × 2743 → 7936 × 2646**. The weighted objective reduced obstacles; it did not reduce total length.
- Cancellation returned `cancelled=true`; the entire before/after audit was identical, and a fresh session reported the same graph baseline fingerprint **9F82B3B0**. The second empty session was cancelled too.
- Compact evidence: `Saved/ForgeCoordination/MaterialBranchLayoutBridge_20261008.json`. Runner startup log: `Saved/Logs/ForgeBranchLayoutBridge_20261008.log`. Only this owned runner was stopped after verification, freeing UE for the user.

### Disk invariants after all checks

All three hashes exactly match the pre-build baseline; Content file count remains **4675**.

| Asset | SHA-256 |
| --- | --- |
| M_PP_CRT_Anomaly | `6BD380243921EB6BE33556739DED95229EBE6F959BC331FD43E17A9CF6F85DE2` |
| M_FlamesCard | `CB463C08424FC98981AFDF272E6AEDFD85A1C0E9B7A512B81C0944B9A57DAEC1` |
| M_Decal_Glow | `421CD3A3FFD3ACC490B14C32D7967CD4E5ACDAB3990C2D53FC7000A49E3075A4` |

## Limits

Estimated rectangles and straight-line segments are not pixel-exact Slate geometry. The Material root output canvas position and its wires remain outside this existing layout interface; implicit named-reroute links are not visible edges. Material functions are treated as their call nodes, not rearranged internally. Arbitrary externally edited Python graphs do not acquire this committer gate automatically. No GPU/performance or artistic appearance claim is made.
