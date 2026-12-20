# Blueprint read expansion — identity and declaration provenance

Verified in isolated Win64 candidates on UE 5.3.2 and UE 5.8.3, 2026-10-09. A partial reading milestone, not general Blueprint authoring or production deployment.

This page records the initial milestone. [Subsequent read evidence](BlueprintReadEvidence.md) adds cached scalar defaults, dependency receipts, pagination and a repaired read-tool registry classification. Its bound-validator tests supersede the initial unbound-gate dispatch claim.

## Select a graph without guessing

Call `Blueprint.inspect_blueprint_structure`, copy the intended graph's inventory `path`, then call `Blueprint.inspect_blueprint_graph` with `asset_path` and `graph_path`.

`graph_name` remains available for unique exact names. At least one nonempty string selector is required. If both are supplied the resolved path's actual name must match. Ambiguous names return `GRAPH_NAME_AMBIGUOUS`; contradicting selectors return `GRAPH_SELECTOR_MISMATCH`; foreign/nonexistent paths return `GRAPH_NOT_FOUND`. Wrong types return `INVALID_ARGUMENT`.

The reader uses `UBlueprint::GetAllGraphs` and requires ownership by the target Blueprint. It covers inventoried macro/nested paths without changing mutation tools' narrower resolver. Existing nodes/pins/edges remain; new fields include exact asset/graph path, graph GUID, `read_only` and dirty flags measured after loading, before and after reading. Normal PostLoad applies; these flags do not prove zero loading effects or disk-byte identity.

## Function declarations

`signature_nodes` retains each function entry/result node separately with GUID and `role`. Entry output data pins represent inputs; result input data pins represent outputs. Execution/self pins are excluded. Parameters retain the existing pin payload, including type/container/map-value identities, defaults and reference/const flags. Multiple result nodes are not collapsed into a guessed authoritative signature.

Entry `declared_extra_flags` is its stored node bitmask. `signature_source=graph_declaration_nodes` is not a freshly compiled UFunction or an inherited signature. Macro tunnels/events are not claimed as function entry/result declarations. The reader does not explicitly compile/save/execute.

## Optional ancestor Blueprint variables

Set `include_inherited_blueprint_variables=true` on structure inspection. This selector is strictly boolean and defaults to false.

- `inherited_blueprint_variables`: ancestor declarations, nearest class first, with declaring Blueprint/class paths. Local `variables` stay separate.
- `declared_default` is ancestor declaration text, not the child's effective CDO value. `value_source=ancestor_declaration_not_effective_default` records this. Names are not deduplicated into guessed overrides.
- `ancestor_classes`: visited superclass identities; empty Blueprint paths mean no Blueprint source found for that class.
- Limits: 256 inherited declarations and 64 ancestors, explicit truncation flags and a visited-class guard.
- `native_members_expanded=false`, `effective_defaults_evaluated=false`, and conservative `inherited_members_expanded=false` remain: not exhaustive member/default/component inspection.

## Verification

The four changed source files are byte-identical between engines, confirmed by SHA256. Transient fixtures test registry dispatch, macro/nested selection, name ambiguity, wrong selectors, input/map-value/output identity, declared flags, ancestor owner/default provenance, inherited truncation and unchanged status/dirty/node count after reading. Existing graph/compiler and session/project safety tests remain selected.

| Engine | Final build | Final selected runtime |
|---|---|---|
| UE 5.8.3 | Attempt 06, 7.937 seconds | Attempt 04, 21.047 seconds; 5 successes, 0 warning successes, 0 failures |
| UE 5.3.2 | Attempt 26, 4.179 seconds | Attempt 11, 16.883 seconds; 2 successes + 3 successes with warnings, 0 failures |

UE 5.3 warnings: AssetRegistry cannot scan nonexistent `/Engine/Transient` disk packages; retained, not suppressed. Only the selected partition was tested. Earlier broad UE 5.3 port blockers remain unresolved.

Diagnosed failures retained: a UE 5.8 template assertion required an explicit raw UClass pointer; the initial inherited selector allowed string-to-boolean coercion, caught by a negative test and fixed with an explicit JSON Boolean check. Test expectations were not weakened.

Not completed here: effective defaults, exhaustive native/inherited members/components, dependency receipts, graph-detail paging, disk save/reopen, external MCP transport invocation, gameplay/PIE, generalized edit session/rollback or expanded authoring types. No production installation or original-plugin changes.
