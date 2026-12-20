# Blueprint expansion — dual-engine baseline

## Scope and authority

This milestone adds read-only structure discovery, not general Blueprint authoring or a production-ready certification. It is staged in isolated candidates; no host-project identity is baked into its code. The new Blueprint changes have been built and automation-tested on UE 5.3.2 and UE 5.8.3. The UE 5.8 candidate retains its native implementation rather than carrying the UE 5.3 port adapters back into it.

## Source-backed capability matrix

| Area | Existing Forge / new milestone | UE 5.3 source | UE 5.8 source | Next verification |
|---|---|---|---|---|
| Parent/generated/skeleton class | New structure reader | UBlueprint fields | Same fields inspected | Compiled disk assets and stale skeletons |
| Local variable declarations | New typed read, capped at 256 | NewVariables / FEdGraphPinType | Same declarations inspected | Inheritance, metadata, CDO values |
| Graph inventory | New event/function/macro/other inventory | UBlueprint::GetAllGraphs | Same API inspected | Nested graphs and ambiguous names |
| Declared interfaces | New direct declarations read | ImplementedInterfaces | Corresponding Blueprint fields | Inherited interfaces and function implementation |
| Local components | New SCS class/name/children inventory | USimpleConstructionScript::GetAllNodes | Same API inspected | Native/inherited/runtime components and attachments |
| Graph nodes/pins/edges | Existing read enhanced with pin IDs, object/container/map types, positions, comments and resolved call function identity | EdGraph/K2 fields | Matching engine types inspected | Pin-type variants and oversized graph paging |
| Function creation and input | Existing function creation; float input only | Kismet editor utilities | Expanded BlueprintEditorLibrary / BlueprintGraphEditor | Typed input/output and flags |
| Member-variable authoring | Existing NiagaraActor / NiagaraSystem; new checkpointed scalar declarations | Shared native scalar descriptions and explicit compile | Same tested native reflection types | Struct/enum/object/soft refs, containers and wider structural recovery |
| Node creation | Existing six node families; reflected function lookup | Native K2/schema path | New editor graph scripting path | Callable-context filtering, latent/pure rules, reconstruction |
| Cleanup | Existing left-to-right position arranger | Existing native implementation | Official layout source also available | Production layout/preservation gate, not merely arrangement |
| Runtime proof | Not added by this milestone | Isolated PIE/functional tests require design | Same verification requirement | Measured events/timers/delegates/lifecycle |
| Dependencies | Not part of new structure payload | AssetRegistry requires separate inventory | Same integration needs audit | Dependency/reference receipt tied to asset identity |

Source references are engine-relative: `Runtime/Engine/Classes/Engine/Blueprint.h`, `Engine/SimpleConstructionScript.h`, `Engine/SCS_Node.h`, `EdGraph/EdGraphPin.h`; `Editor/BlueprintEditorLibrary/Public/BlueprintEditorLibrary.h`. The 5.8 installation also contains `Editor/BlueprintEditorLibrary/Private/BlueprintEditorLibrary/BlueprintGraphEditor.h` and `Plugins/Experimental/Toolsets/EditorToolset/Content/Python/editor_toolset/toolsets/blueprint.py`. Private header availability does not imply a stable exported C++ integration contract.

Epic's [5.8 release notes](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-5-8-release-notes) describe the expanded scripting API. [Unreal MCP](https://dev.epicgames.com/documentation/unreal-engine/unreal-mcp-in-unreal-editor) remains experimental. Do not automatically enable it or replace Forge's safety/session protocol merely because the source is present.

## New read contract

Discover `Blueprint.inspect_blueprint_structure` and invoke through `call_tool` with `arguments.asset_path`. It returns:

- exact asset, parent, generated and skeleton class paths;
- compile-status enum value (stored state, not a fresh compile result);
- local variable name/GUID/category/declared default and structured pin type;
- graph name/path/GUID/kind and node count;
- directly declared interface class paths;
- local SCS component names/classes/child names;
- per-list truncation flags, a 256-entry output cap, and package dirty flags measured after loading and after reading.

Object loading follows Unreal's normal PostLoad behavior. The reader itself does not call compile/save, create a CDO or execute Blueprint logic; loading an unloaded asset may load dependencies or trigger engine PostLoad work. Dirty-flag equality is not proof of byte-level equality or zero engine-side loading effects. No disk asset is written by the test fixture.

`declared_default` is declaration text, not an evaluated runtime value. Missing generated classes remain empty rather than causing an implicit compile. `inherited_members_expanded=false` and `runtime_components_expanded=false` remain conservative limits. The [read expansion](BlueprintReadExpansion.md) supports exact owned macro/nested graph paths, function declarations and ancestor variable provenance. The subsequent [read evidence milestone](BlueprintReadEvidence.md) adds selected scalar values from existing generated-class CDOs, on-disk direct dependency receipts, graph paging and bound-validator read/write tests. Fresh-compile defaults, complex default types and exhaustive inherited inspection remain pending.

Existing graph output keeps its original keys and adds fields. A missing resolved function is reported, not guessed. The enhanced reader does not imply broader node authoring support.

## Architecture direction

Keep one project-neutral schema and safety contract. Share native reflection/K2 operations that match both versions. Isolate only actual version differences in adapters. Evaluate the official 5.8 graph tools as an implementation option, not an automatically trusted bypass. The 5.3 implementation must not require 5.8-only scripting classes.

Each future authoring operation needs explicit scope, callable/type validation, edit-session identity, stale-state detection, rollback behavior, structured diagnostics and save receipts. An existing FScopedTransaction is not an atomic multi-step authoring session. Current tools must not be advertised as such.

The first bounded [graph edit checkpoint contract](BlueprintGraphEditPlan.md) now covers node moves and native Branch condition literals only. Legacy authoring, broad typed graph edits, durable rollback and full asset snapshots remain separate work.

The [scalar declaration extension](BlueprintScalarDeclarations.md) adds bool/int32/float/double/name/string class-member declarations through that plan. Native compiled types/defaults are tested in isolated fixtures; no implicit skeleton compilation, multi-asset inheritance edits, general structural rollback or durable snapshot is claimed.

## Delivery sequence

1. Extend reading: inherited members, exact graph-path addressing, function signatures/flags, CDO/default distinction and dependency receipts; bounded paging for graph detail.
2. Define the Blueprint edit-plan/session/rollback contract before broadening mutations.
3. Add supported types and function outputs, component construction and event binding in small tested groups.
4. Add data/execution-flow-aware cleanup with semantic preservation checks; do not reuse Material layout unchanged for Blueprint execution graphs.
5. Validate in-memory logic, disk save/reopen, PIE behavior and lifecycle separately on both engines.
6. Audit Data Assets/Data Tables, Enhanced Input, Sequencer, camera/audio and asset lifecycle for gaps before adding new toolsets. UMG/animation/PCG are later scope, not currently claimed missing or implemented.

## Evidence and limitations

UE 5.3 incremental build 21 initially failed at link because the cached UBT makefile omitted a newly added source file. Build 22 succeeded after `-gather` (5.517 seconds); build 23 succeeded after registration/graph-identity refinements (6.784 seconds). This was build-system source discovery, not an engine API fallback or a removed feature.

Automation covers a transient Actor Blueprint, invalid input, exact parent/type identity, local-list truncation, no deletion of declarations, stored status/dirty-flag preservation, and registration dispatch without authoring approval. Existing Blueprint graph and compiler-diagnostics tests remain selected. Detailed final results are retained outside the plugin in the trial's runtime report.

Final isolated UE 5.3 test partition: 2 successes + 2 successes with warnings, zero failures across four selectors, NullRHI. Warnings are retained, not suppressed. This proves the tested in-memory read/registry contract, not on-disk roundtrip or rendering.

UE 5.8.3 build attempt 01 failed in Niagara test-fixture APIs accidentally copied from the UE 5.3 candidate. The three affected fixtures were restored to native UE 5.8 source, retaining only the project-neutral sandbox guard. Build attempt 02 succeeded (278.236 seconds). No tests or native features were disabled to obtain success.

The UE 5.8 NullRHI automation partition passed all five selectors: Blueprint CompileDiagnosticsContract, GraphOperations, StructureInspection, MCP SessionIsolation and Safety ProjectNeutralSandboxIdentity. Test result: 5 successes, 0 warning successes, 0 failures; process duration 54.754 seconds. An engine startup directory-watcher warning for the empty sandbox's absent Content directory is retained in the raw log; it is not a test warning or an asset-loading certification. See [UE 5.8 verification](BlueprintUE58Verification.md).

No new code is loaded in any production editor. On-disk Blueprint save/reopen, inherited-component fidelity, graph kinds beyond tested macro/nested/function fixtures, transport invocation of this new tool and gameplay/visual verification remain unverified. The selected runtime partition is not a full Forge regression suite. Earlier UE 5.3 port release blockers remain open.
