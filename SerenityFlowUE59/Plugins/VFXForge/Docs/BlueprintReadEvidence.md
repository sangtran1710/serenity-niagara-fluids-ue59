# Blueprint read evidence — cached defaults, dependencies and graph pages

Win64 isolated validation: UE 5.3.2 and UE 5.8.3, 2026-10-09. Builds and six selected automation tests pass. Not a production deployment or full Blueprint certification.

## Existing generated-class defaults

Call `Blueprint.inspect_blueprint_cached_defaults` with `asset_path` and `property_names` (1–64 unique exact reflected property names). Duplicate names are checked using Unreal FName identity; invalid name length is refused before reflection. Supported scalar types: boolean, numeric, enum, name and string. Object references, structs, containers and static arrays are explicitly unsupported, not silently serialized or traversed.

The reader loads the Blueprint normally and uses only `GeneratedClass->GetDefaultObject(false)`. It does not explicitly construct a CDO, compile, instantiate gameplay objects or save. Normal asset loading/PostLoad can still perform engine-side work. Missing generated classes/CDOs return `GENERATED_CLASS_UNAVAILABLE` or `CACHED_CDO_UNAVAILABLE`; no fallback to parent/skeleton defaults or implicit creation.

Each requested property reports `available`, `property_not_found` or `unsupported_type`, owner path and C++ type when found. `value_text` uses native scalar text representation. Enum values are underlying numeric text, not guessed labels. Strings are capped at 4096 characters with `value_truncated`. `all_requested_values_available=false` means at least one missing, unsupported or truncated value. A successful inspection is not a claim that every requested value is available.

Receipts include exact asset/class/CDO paths, stored compile status, dirty flags after loading, `explicit_cdo_creation_requested=false` and `fresh_compile_verified=false`. The source is an existing generated-class CDO, not declaration text, an actor runtime instance or a freshly compiled guarantee. If the Blueprint is dirty/outdated, its cached class may not represent current edits. Do not treat this receipt as authoring approval or a fresh compile result.

## Cached on-disk dependencies

Call `Blueprint.inspect_blueprint_dependencies` with `asset_path`. The reader requires an exact AssetRegistry on-disk asset record before querying that Blueprint's package. It returns sorted direct Package-category dependency identifiers and native property flags, capped at 256 with truncation and observed match count. No recursive closure, search/cook/manage category expansion or loaded-object reference traversal is performed.

Receipt fields: asset/package identity, UTC capture time, `on_disk_asset_indexed`, `query_succeeded`, `registry_loading`, `status`, `package_dirty`, `includes_unsaved_edits=false`, `source=asset_registry_cached_on_disk_direct_package_dependencies`. Status is `not_indexed_on_disk`, `registry_loading`, `not_available` or `available`. The cached registry is not refreshed or waited on by the tool. It is not an atomic disk hash or proof that the file/cache matches unsaved edits.

`success=true` means a structured receipt was produced. A failed/unknown dependency query is not proof of no dependencies; check status/query/index/loading/truncation. Prefer existing AssetRegistry tools for filtered/closure audits where supported.

## Graph pagination with stale-state refusal

`Blueprint.inspect_blueprint_graph` now defaults to `node_offset=0`, `node_limit=128`, `pin_limit=128` per node/signature, and `edge_limit=2048` per page. Maximums: 256 nodes, 1024 pins and 8192 edges. These are count limits, not a hard response-byte limit.

1. Select an exact owned `graph_path` (or a unique name) and read the first page.
2. Retain `graph_revision` and `next_node_offset`.
3. Request subsequent pages using that offset and `expected_graph_revision`.
4. On `STALE_GRAPH_REVISION`, discard the collected pages and restart at offset zero.

The revision fingerprints exact graph identity and inspected node metadata, pin payloads and outgoing links, including unreturned nodes/pins/edges. It is a structural observation ticket, not a save revision, mutation authorization, CDO/dependency snapshot or semantic-equivalence certificate. Computing it traverses the graph on every call; paging bounds returned records, not traversal cost. Wrong numeric types/fractions/ranges are refused; nonzero offsets without a ticket return `GRAPH_REVISION_REQUIRED`.

`node_count` is the total non-null node count, `returned_node_count` the page size. `has_more_nodes` and `next_node_offset` drive paging. Edges are outgoing links from page nodes, including destinations outside the page. Signature declarations are from page nodes only. Respect `pins_truncated`, `parameters_truncated` and `edges_truncated`; increase supported limits or use smaller node pages, and never label an incomplete response as the whole graph. Extremely oversized pin/edge records may remain unsupported at the hard caps. Macro tunnel semantics are not function signatures.

## Read/write control

The registry now classifies structure, graph, cached-default and dependency inspections as read tools. No other Blueprint mutation is exempted. Tests bind a validator that denies all authoring: reads bypass it; function creation invokes it and is denied without changing the graph. Earlier unbound-validator tests did not establish this behavior; the gap is repaired, not hidden.

## Verification and remaining scope

UE 5.8.3: build 09 succeeded in 13.182 seconds; runtime 07 passed six selectors with no test warnings/failures in 20.913 seconds. UE 5.3.2: build 30 succeeded in 5.363 seconds; runtime 12 passed six selectors in 42.153 seconds (3 successes plus 3 successes with warnings). The UE 5.3 warnings concern `/Engine/Transient` disk scanning in older fixtures and are retained. The new ReadEvidence selector has no warning/error entries on either engine.

The positive dependency fixture is the engine's existing sky Blueprint; test setup explicitly scans its known file read-only, while the production reader does not scan. Other fixtures remain transient. Cached-default tests verify an inherited numeric override, absent class/CDO refusal without construction, unsupported/missing properties and name validation. Graph tests cover page boundaries, cross-page edges, an unreturned node invalidating the ticket, and explicit pin/edge truncation. Five shared Blueprint files are byte-identical across candidates; registry code differs only by a pre-existing blank line.

Original plugins remain unchanged. No deployment, asset save, map/stash mutation, commit/push or Computer Use. External MCP transport, Blueprint save/reopen, gameplay/PIE, exhaustive inherited/native components/members, complex default types, full graph semantics and full Forge regression remain unverified or pending. Generalized edit-plan/session/rollback and expanded authoring are separate next milestones. UE 5.3 DataChannel/material-rendering release blockers remain open.
