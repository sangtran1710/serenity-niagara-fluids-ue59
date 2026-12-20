# Material tooling implementation plan

Approved by the user on 2026-10-08. Codex leads and independently reviews; Antigravity implements with Flash 3.8 High.

## Current milestone

1. Audit existing registered Material inspection/editing capabilities from actual schemas, implementations and tests.
2. Check graph inspection for practical gaps; document rather than broaden this patch without a concrete defect.
3. Add `Material.stage_batch_material_graph`, atomically staging expressions, connections, material outputs and comments.
4. Accept `max_staged_operations` alongside legacy `instruction_budget` in MaterialAnalysis plans, with unchanged defaults and recipe constraints.
5. Build the UE 5.8.3 project, run targeted staging/budget/inspection regressions and verify the external tool contract where available.

## Contracts for this milestone

- Default plan budget remains 120; integral numeric values in 1..2000. Both input names with equal values are accepted; conflicting values return `BUDGET_FIELD_CONFLICT`. Output preserves the legacy field and reports the new field with the same effective value.
- Existing ElectricRadialRing2D recipe cap remains 120.
- Plan budget counts all staged graph operations except moves/comments. The independent hard session limit counts all operations, including layout, and remains 1024. Plan budget is enforced at the existing commit boundary; the batch tool does not invent a plan requirement.
- A batch has at most 128 expressions, 256 connections, 32 outputs and 32 comments, and at most 512 KiB of canonical compact UTF-8 JSON. This is a tool-body limit after parsing; the HTTP server already has a separate 16 MiB raw request limit.
- Candidate validation includes the previous session and baseline material. Only the commit requirement for a connected material output may be relaxed for incomplete staging. Existing reference, property, pin/output and cycle checks remain enabled; shader compilation/type validity are not certified by staging.
- Final session update is a single bounded append after validation. Any refusal leaves prior staged operations and the target unchanged. New JSON properties must be owned independently from caller objects.
- Batch staging does not compile, apply, or save the material. Commit keeps its existing knowledge, approved-plan and compile gates.
- Aliases use the existing `alias:<name>` format; existing nodes use `material-expression:<GUID>`. Expressions are staged before connections, so expression-array order does not constrain wire references.

## Verification

Use unsaved, owned test fixtures. Cover valid 50-node graph staging; a late invalid pin on a nonempty session; unknown refs/properties/output indexes; cycles; batch/aggregate limits; budget compatibility/default/ranges; and the new tool's knowledge-gate registration. Check target fingerprint and dirty state across success/refusal. Keep evidence paths and process exits alongside automation JSON results. Measure staging time without promising a hardware-independent 500 ms threshold.

Original source snapshot: `Saved/ForgeCoordination/MaterialPhase1Baseline_20261008` (50 existing Material-related source/header/test files including ToolRegistry).

Pre-build project evidence on 2026-10-08: 4672 files under Content. Protected hashes captured fresh (do not replace today's map baseline with an older chat value):

| File | SHA-256 |
| --- | --- |
| Content/NiagaraExamples/FX_Explosions/NS_Explosion.uasset | 1677EE71E9A62B200F903FDAC0ACCFD7A26D03B4B1485431D0C4BBA17790351B |
| Content/VFXTest/Maps/L_VFX.umap | D6ACAB3DCCB39079743DEF61916EF7FA8F61AACDF30BEE7C0698E32129D63BAA |
| Content/VFXTest/VFX/NS_MagneticCore.uasset | C6043753CF815EC6224CE017929D6DE13B531EA4684400C4AD8E5FE6F4989D18 |
| Saved/ForgePersistence/a1b2c3d4e5f60718293a4b5c6d7e8f90/NS_RoundtripSystem.uasset | 83771D7BA228B6DE8D93CDD065DC0DE6CDBAF7B9E09161E28038CC902111F595 |
| Saved/ForgePersistence/c3d4e5f60718293a4b5c6d7e8f90a1b2/NS_RoundtripSystem.uasset | A397E0B4AC79F96847A3F43BB02B14FB012AC9747681FCB2812F501931C578DE |

No production Content writes are required. Current milestone does not include shader budget enforcement, new expression families, function search, lifecycle tools, SD deployment or reopening the stopped Energy Orb exercise.

## Lead review record

Source candidate 1 was not accepted for build. Independent review found private-handler calls in tests, mismatched validator error identifiers, implicit JSON type coercion and unchecked int32 conversions, underspecified array item schemas, missing aggregate-limit/deep-ownership checks, and unsupported claims in the capability report. A bounded corrective handoff (`2ae10a1cf62b`) was issued to Antigravity after challenge `84fdf19f163e`. Build/runtime verification remains pending until the corrective candidate passes review.

The corrective candidate added public-registry test execution, a separate real Knowledge Gateway refusal test, nested item schemas, strict numeric/string parsing, and ten focused automation selectors. Codex corrected two shared-pointer argument mistakes in JSON duplication, two references to a misnamed test variable, and missing comment dimensions in the aggregate-limit fixture; removed an unused schema helper; and added success-path fingerprint/dirty preservation plus elapsed-time logging. Source is ready for compiler verification, not yet marked build/test PASS.

Execution gate: UE 5.8.3 PID 19424 is still running this exact project (confirmed by process command line and VFX Forge session identity, server instance A688607D470C26ACD5F9F5ABE0D4EDC5). Its creation time is 09:02:34 local, so an earlier empty process check must not be interpreted as proof it was closed. A normal CloseMainWindow request returned true but the editor remained open; no forced termination or discard was attempted. Editor log contains an autosave of M_CRT_Anti_Test_Auto1. User was asked to save and close; full build and automation remain pending this boundary.

Continued coordination on 2026-10-08: Cursor completed an independent bounded source preflight with no concrete blocker; build/test still pending. Anti's next-scope audit established that MaterialInstance tools already exist but inspection omits effective inherited scalar/vector/texture parameters. A separate additive inspection-only source candidate is assigned to Anti (handoff 648fff72a7bf); no writer changes or acceptance before verification. Cursor is separately repairing launcher early-failure notification; ownership and receipts are tracked in `Saved/ForgeCoordination/MaterialCoordination_20261008.md`. Both workers must send actual completion callbacks before stopping for lead review.

## Following milestones

- Material Instance inherited/effective/override values and scoped parameter editing.
- Material Function discovery, signatures and bounded dependencies.
- Task-driven expression additions with exact native classes/pins and representative compile checks.
- Repeatable rendered review and shader statistics, followed by a bounded agent material exercise.

Technical validity, reviewed appearance and measured performance are separate completion criteria. Completing this tooling milestone does not certify general material art competence.
