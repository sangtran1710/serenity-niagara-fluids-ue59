> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Material graph cleanup redesign

## Current status: horizontal/label v2 built; 21/21 combined tests passed

The historical v1 evidence below does **not** verify the current `horizontal_organization_v2` source changes; current evidence is recorded in this section. The current preset retains grouping, orders the contracted dependency graph left-to-right, reserves the far-right output, removes branding from generated comments, and replaces internal reroute display codes with actual source/pin captions. Strongly connected components handle mutually dependent existing groups without rewriting their membership; these components can contain internal back-links and are reported, not described as a strictly monotonic shader graph.

Recognizable v1 generated labels can migrate through the normal locked cleanup session. Display names are separate from shader-value preservation but remain part of the exact conflict/rollback baseline. A label migration must validate all targets before writing, cannot rewrite unrecognized authored labels, preserves reroute GUID bindings, and restores labels on commit failure. New passing automation cases cover legacy migration/rollback and authored-label protection, in addition to the existing replay/repeat and preservation cases.

Build attempt `Saved/Logs/ForgeMaterialHorizontalLabelsBuild_20261009.log` was refused before compilation because Live Coding remained active. Read-only inspection found interactive PID 23136; the user subsequently closed it. No forced process termination, Hot Reload, or live Material mutation was performed.

### Current build and runtime evidence, 2026-10-09

- Initial closed-editor build: `Saved/Logs/ForgeMaterialHorizontalLabelsClosedBuild_20261009.log`, 27/27 actions, succeeded, total 26.71 seconds.
- First combined run: `Saved/Automation/ForgeMaterialHorizontalLabels_20261009/index.json`, 19/21 passed, two selectors failed. Component size storage used an uninitialized `FIntPoint` default constructor, producing nonsensical widths and repeat drift. Explicit zero initialization repaired the cause; no acceptance assertions or preservation gates were weakened.
- Final incremental build: `Saved/Logs/ForgeMaterialHorizontalLabelsInitBuild_20261009.log`, 4/4 actions, succeeded, total 11.08 seconds.
- Final combined run: `Saved/Automation/ForgeMaterialHorizontalLabelsClosure_20261009/index.json`, log `Saved/Logs/ForgeMaterialHorizontalLabelsClosure_20261009.log`: **21/21 passed**, 20 clean successes, one success with the existing deliberate invalid-shader rollback warning, zero failed/not-run; aggregate test duration 4.9535 seconds (not editor process wall time). Coverage: 7 GraphCleanup, 6 BranchLayout, 6 LayoutGate, 2 NamedReroute. All seven GraphCleanup selectors passed without test warnings/errors. Startup retains unrelated existing Blueprint issues; this is not a globally warning-free project claim.
- Native structured discovery on the first v2 binary selected project `D:/01_Work_Projects/ExampleProject/`, UE `5.8.3-58210709+++UE5+Release-5.8`, PID 56524, server `70A2B2A0472BE87D45B431B8B87B0D18`. `describe_toolset(Material)` returned the new horizontal/label description for `stage_clean_material_graph`, `requires_knowledge_gate=true`, and the existing required `edit_session_id` / `analysis_id` schema. The final repair changes initialization only, not tool registration. Final-run PID 11372 identity selection succeeded, but that process exited before description; this unavailable call is not counted as final-binary discovery. No public HTTP asset stage/commit/save test was performed in this revision.

### Current read-only copy measurements

| Source Material | Blocks | New declarations | New usages | Width × height | Local crossings | Wire obstacles |
| --- | ---: | ---: | ---: | --- | ---: | ---: |
| M_FlamesCard | 18 | 31 | 42 | 12326 × 3797 | 0 | 0 |
| M_Decal_Glow | 10 | 8 | 14 | 6085 × 2289 | 0 | 0 |
| M_PP_CRT_Anomaly, previously organized v1 source | 28 | 0 | 0 | 13068 × 6674 | 0 | 0 |

These are estimated graph units, not Slate pixel measurements. The current tests independently verify the rightmost root, original shader connections/values, organization, and exact repeat stability on transient copies. The saved v1 graph is a regression input, not an asset-name-specific code path. This revision preserves its groups and existing routes, migrates recognized display labels, and does not add more routes. New route labels use source captions/parameter names and meaningful output channels where available; duplicate captions receive readable numeric suffixes only. This does not infer semantic art intent from an arbitrary Add/Lerp node.

All test editor processes exited. Pre/post disk hashes for this revision are identical:

| Asset | SHA-256 |
| --- | --- |
| M_PP_CRT_Anomaly | 0663401DEC2B577BC34908A771AB63E42FD3AED3AFC2F9CA60221AE22CC9521B |
| M_FlamesCard | CB463C08424FC98981AFDF272E6AEDFD85A1C0E9B7A512B81C0944B9A57DAEC1 |
| M_Decal_Glow | 421CD3A3FFD3ACC490B14C32D7967CD4E5ACDAB3990C2D53FC7000A49E3075A4 |

The CRT hash differs from the historical pre-v1 value below because the separate Antigravity run saved the v1 organization before this revision. It is not a test write. No original Material was saved by this verification. Reopen UE to load the final DLL and let the requested agent run the normal approved cleanup workflow. Actual user-asset save/reopen, visual appearance equivalence, exact editor geometry, artist acceptance, and performance certification remain unperformed; numeric acceptance does not certify arbitrary production graphs.

## Historical v1 status: built; organization and preservation automation passed

Target: ExampleProject, UE 5.8.3 CL 58210709, Win64 Development / D3D12 SM6. The user closed the interactive editor before builds. Verification uses isolated `UnrealEditor-Cmd` processes and unsaved private copies. Production Materials have not been reorganized or saved by this task. Artist approval, exact Slate geometry, rendered equivalence and shader-performance certification remain separate, unperformed checks.

## Goal

The scope is a reusable Material-graph organization capability for future effects. The production planner does not select behavior by a Material asset name/path or effect label. Its inputs are graph dependencies, output/pin connections, consumer counts, authored comment membership and estimated geometry. Concrete asset names below identify regression evidence only; they are neither a supported-asset whitelist nor production special cases. Passing these examples does not prove arbitrary graphs are supported.

A short instruction such as "clean graph" must select a concrete default workflow, not require the user to specify node positions, comments or routing. The legacy geometry-only arranger remains for position-only requests. Project instructions, tool discovery descriptions, and quickstart now identify `Material.stage_clean_material_graph` as the cleanup entry point.

This is a Forge organization preset, not a claim that a structural algorithm understands arbitrary shader art or replicates Epic's authoring decisions.

## Historical v1 contract (horizontal/label changes superseded above)

- Read-only planning on a transient owned Material duplicate; no explicit compile request, save or UI automation in planning. UE object lifecycle hooks still run during duplication. Invalid cycles are rejected before duplication.
- Keep original nodes, constants, parameters and existing named-route bindings. Preserve unambiguous authored comment membership and titles.
- Build bounded dependency blocks for unboxed nodes (12 original nodes / fewer than 5 local dependency levels), use actual terminal captions as neutral labels, retain disconnected work separately.
- Replace visible cross-block wires and shared-source fan-out with native named declarations/usages. Local declarations sit near their source rather than being forced to the far edge of a block. Existing transport taps/bindings do not count as extra shader consumers on repeat cleanup. Declarations preserve original output index and canonical channel selection; noncanonical selections refuse rather than being guessed.
- Arrange locally through the existing bounded branch optimizer, pack blocks in a two-column reading layout, place the Material root in a conservatively reserved output area.
- Enforce complete estimated measurement, no node/comment overlap or protrusion, no backward/obstructed expression wires, no unboxed nodes or visible cross-block wires, and a reserved root area. Local wire crossings remain reported; zero crossings is not claimed as a universal standard.
- Refuse ambiguous handles/comment membership, cycles including implicit route links, unsupported connected root outputs, or operation/measurement limits. No partial plan is staged.
- Lock the fresh cleanup session against appended content operations. Recheck original connection identities, output indices, masks, editable values, inline output constants and root area inside the commit transaction before compile/save. A failed cleanup check restores nodes, comments, inputs, root position and package dirty state.
- Exact source baseline includes editable values, comments and root placement, in addition to the older session fingerprint.
- No screenshots required for this structural acceptance; shader rendered appearance and performance are separate evidence.

## Native source basis

Installed UE source `Engine/Source/Runtime/Engine/Private/Materials/MaterialExpressions.cpp`: `UMaterialExpressionNamedRerouteDeclaration::Compile` forwards to `Input.Compile`; `UMaterialExpressionNamedRerouteUsage::Compile` checks the declaration and forwards to it. This supports transparent routing, not a blanket inference that unchanged instruction counts prove equivalence.

## Executed tests

Selector `VFXForge.Material.GraphCleanup`:

1. OrganizationAndRepeat: private shared-source chain, retained orphan, read-only planning, original connections/values, independent organization audit and repeat stability.
2. FailClosed: noncanonical masks, disconnected cycles and ambiguous handles emit no operations.
3. AtomicSessionLock: fresh plan staging and refusal of single/batch mixed edits without partial append.
4. CommitAndRollback: inject a valid but semantically wrong connection; require exact rollback, then compile a correct unsaved fixture commit.
5. RealAssetsReadOnly: plan and validate on `M_FlamesCard`, `M_Decal_Glow`, `M_PP_CRT_Anomaly`; replay on owned transient copies, independently check original connections/values and organization, then repeat and require zero added signals/usages and exact layout stability. Original signatures/dirty flags remain unchanged. No source assets are saved.

Final combined report: `Saved/Automation/ForgeMaterialCleanupClosure_20261009/index.json`; log: `Saved/Logs/ForgeMaterialCleanupClosure_20261009.log`. **19/19 passed**: 5 GraphCleanup, 6 BranchLayout, 6 LayoutGate, 2 NamedReroute. Report records 18 clean successes, 1 success with warning, 0 failed, 4.3029 seconds aggregate test duration (not process wall time). The warning belongs to the existing intentional invalid-shader rollback test `LayoutGate.PreviewsAndCommentRollbackOnFailure` (missing Sine input). All 5 new cleanup tests have zero test warnings/errors. Startup logs also contain existing Serath / IndustrialFactory Blueprint issues; this is not a claim of a globally error-free project log.

Latest source build: `Saved/Logs/ForgeMaterialCleanupRepeatBuild_20261009.log`, 4/4 actions, succeeded, executor 8.52 seconds, total 9.65 seconds. Preceding expanded-test build: `ForgeMaterialCleanupReplayBuild_20261009.log`, 8/8 actions, succeeded, total 13.78 seconds. These are incremental builds, not full clean builds.

An additional final-binary run passed all 5 GraphCleanup tests with 0 errors/warnings, aggregate 3.2190 seconds: `Saved/Automation/ForgeMaterialCleanupBridge_20261009/index.json`, `Saved/Logs/ForgeMaterialCleanupBridge_20261009.log`. The folder name does not imply an HTTP mutation test.

### Structured bridge discovery

During the combined `ForgeMaterialCleanupFinal_20261009` run, native `list_sessions` / `select_session` confirmed project `D:/01_Work_Projects/ExampleProject/`, UE `5.8.3-58210709+++UE5+Release-5.8`, PID 38432, server instance `B53E2CBA4885D3DE0CEB2DB44C3D4748`, endpoint `http://127.0.0.1:19090/mcp`. `describe_toolset(Material)` successfully returned `stage_clean_material_graph`, the default-cleanup description, `requires_knowledge_gate=true`, and schema requiring only `edit_session_id` and `analysis_id` (no manual layout settings).

Subsequent changes fixed fan-out repeat counting and expanded tests, not tool registration/schema. A later PID 56500 identity selection succeeded, but its process exited before discovery and the connector correctly refused the unavailable editor; another discovery attempt was outside the short-lived test process window. Do not count these unavailable-session calls as successful bridge evidence. Public HTTP stage/validate/commit of a real user asset and interaction with the open Material Editor remain unperformed. All isolated processes exited; reopening the editor loads the new DLL.

### Measured first cleanup on real-asset copies

| Source Material | Blocks | New declarations | New usages | Rack width × height | Local crossings | Wires through nodes |
| --- | ---: | ---: | ---: | --- | ---: | ---: |
| M_FlamesCard | 18 | 31 | 42 | 4724 × 7228 | 0 | 0 |
| M_Decal_Glow | 10 | 8 | 14 | 2963 × 3694 | 0 | 0 |
| M_PP_CRT_Anomaly | 28 | 36 | 63 | 4533 × 10875 | 2 | 0 |

All three copy replays passed independent organization checks and original connection/value preservation; repeat cleanup created no declarations/usages and had exact baseline stability. Dimensions are graph units from conservative estimates, not screen pixels. The CRT result remains tall, adds transparent routing nodes and retains two local crossings. This structural preset is not a semantic shader refactor, artistic ranking, Material Function extraction or guarantee of an Epic-authored layout.

### Repair history (failed runs retained)

- Initial build exposed invalid `auto*` inference from UE `TObjectPtr` collections; fixed with explicit raw pointer types in new code.
- Initial rollback fixture compared uninitialized derived `UsedShadingModels` against UE's post-edit initialized value. The fixture now compiles its baseline before testing; production preservation checks were not weakened.
- `ForgeMaterialCleanupDiagnostic_20261009`: two organization failures with one obstructed wire each. Moving signal declarations near their source resolved the Decal/fixture obstruction. `ForgeMaterialCleanupTap_20261009` then exposed a CRT shared Constant-to-Lerp wire through Subtract. Routing shared fan-out resolved it without relaxing the zero-obstacle gate.
- `ForgeMaterialCleanupFinal_20261009`: first 19/19 pass with initial test scope. Strengthened real-asset replay/repeat tests in `ForgeMaterialCleanupReplay_20261009` exposed redundant taps on a second cleanup of Flames/Decal (4/2 declarations). Counting actual shader consumers rather than existing transport declarations/bindings fixed the cause. Final closure includes the stronger tests, not the earlier weaker pass.

## Post-verification preservation check

Disk SHA-256 checks after the final combined closure run on 2026-10-09 still match the pre-redesign values:

| Asset | SHA-256 |
| --- | --- |
| M_PP_CRT_Anomaly | 8B63E02D9F57190C74F4545A1CE7A1424D19BEA011BF78A599893B8B72C49AF7 |
| M_FlamesCard | CB463C08424FC98981AFDF272E6AEDFD85A1C0E9B7A512B81C0944B9A57DAEC1 |
| M_Decal_Glow | 421CD3A3FFD3ACC490B14C32D7967CD4E5ACDAB3990C2D53FC7000A49E3075A4 |

These checks prove only that these three on-disk assets were not changed. Planner/copy replay/preservation evidence comes from the tests above, not from file hashes. No rendered shader comparison, performance measurement, graph screenshot or artist sign-off was performed. An agent can now try the simple cleanup request through the approved Forge workflow, but must report the returned scope and any refusal rather than bypassing it.
