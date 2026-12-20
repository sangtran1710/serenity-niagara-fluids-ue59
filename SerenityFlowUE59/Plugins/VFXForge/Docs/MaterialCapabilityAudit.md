> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# VFX Forge Material Tooling Capability Audit

**Date:** 2026-10-08  
**Scope:** Milestone 1 Repair (`FORGE-MATERIAL-PHASE1-REPAIR-01`)  
**Target:** Unreal Engine 5.8.3 (`ExampleProject`)  
**Baseline Snapshot:** `Saved/ForgeCoordination/MaterialPhase1Baseline_20261008` (50 files preserved)

---

## 1. Executive Summary

This document provides a source-cited audit of VFX Forge's Material inspection, staging, and validation infrastructure. It establishes the exact capabilities, schema contracts, memory boundaries, and execution models based on source code in `Plugins/VFXForge/Source/VFXForge/`.

No unsupported live execution passes or unverified shader platform assumptions are claimed. All observations cite verified C++ source code.

---

## 2. Material Graph Inspection Architecture

The inspection layer provides read-only queries over committed `UMaterial` and `UMaterialFunctionInterface` assets on the Unreal Game Thread.

### 2.1 Core Graph Inspection: `inspect_material`
* **Implementation:** `FVFXForgeMaterialInspection::Inspect` in [`VFXForgeMaterialInspection.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialInspection.cpp).
* **Capabilities:**
  - Loads `/Game/` and `/Engine/` materials via `FVFXForgeMaterialInspection::LoadMaterial`.
  - Supports both `UMaterial` and `UMaterialFunctionInterface`. Function instances resolve to their underlying base graph; instance parameter overrides are not baked into node defaults.
  - Asset vs. Editor Preview Boundary: Queries inspect the committed asset on disk/memory; unapplied editor preview changes in open Material Editor tabs are not included.
  - Scans `Material->GetExpressionCollection().Expressions` and `EditorComments`.
  - Stable GUID handles: `material-expression:<GUID>`.
  - Paging and limits: Default max nodes = 100 (`FVFXForgeMaterialInspection::DefaultMaxNodes`), hard ceiling = 250 (`FVFXForgeMaterialInspection::HardMaxNodes`).
  - Supports windowed offset retrieval (`next_offset`) or exact handle sets (`NodeHandles`).
  - Inline constants: Detects overridden output inline constants (`IsOutputInlineConstant`) to distinguish editor-overridden outputs from graph connections.
  - Deterministic fingerprints: `BuildGraphFingerprint` returns an eight-digit CRC32 over recorded graph state for optimistic edit checks. It is not a cryptographic asset hash.
  - Detects duplicate GUID handles (`CollectDuplicateHandles`) to identify non-addressable nodes.

### 2.2 Structural and Semantic Queries
* **`get_material_editor_context`:** ([`VFXForgeMaterialToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialToolset.cpp))
  - Inspects open Slate `IMaterialEditor` tabs.
  - Surfaces focused editor state, selected expression handles, and dirty package status.
* **`inspect_material_region`:** ([`VFXForgeMaterialToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialToolset.cpp))
  - Bounds query scoping expressions strictly contained within a comment box handle.
  - Returns internal, incoming, and outgoing connection topology.
* **`trace_material_flow`:** ([`VFXForgeMaterialToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialToolset.cpp))
  - Directed DAG traversal upstream, downstream, or bidirectional from an expression handle or material output.
* **`get_material_shader_stats`:** ([`VFXForgeMaterialInspection.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialInspection.cpp))
  - Synchronously invokes editor compilation for the current `EShaderPlatform`.
  - Reports ALU instruction counts (vertex/pixel), texture samplers, interpolators, and sampled texture memory.
* **`describe_material_function`:** ([`VFXForgeMaterialToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialToolset.cpp))
  - Resolves `UMaterialFunctionInterface` under `/Engine/Functions/` or `/Game/`.
  - Reflects exact typed inputs (`FFunctionExpressionInput`) and outputs (`FFunctionExpressionOutput`).
* **`audit_material_layout`:** ([`VFXForgeMaterialLayout.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialLayout.cpp))
  - Audits node overlap, comment box boundaries, backward wires, and crossing counts.

---

## 3. Existing Material Staging and Editing Infrastructure

### 3.1 Session Lifecycle
* **Store:** `FVFXForgeMaterialEditSessionStore` ([`VFXForgeMaterialEditSessionStore.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialEditSessionStore.cpp))
  - In-memory `TMap<FString, FVFXForgeMaterialEditSession>`.
  - Maximum 64 concurrent sessions (`MaxSessions`).
  - Hard aggregate operation cap = 1024 (`MaxOperationsPerSession`), counting all operations including comments and moves.
* **Tools:**
  - `create_material`: Creates clean `/Game/` material and opens session.
  - `begin_material_edit`: Records baseline fingerprint and starts session on existing material.
  - `get_material_edit`: Queries current staged operations plan.
  - `cancel_material_edit`: Closes and discards session without modifying asset.

### 3.2 Single-Operation Staging Tools
* `stage_add_expression`: Stages single expression by alias (`alias:<name>`).
* `stage_connect_expressions`: Stages single connection between node pins.
* `stage_connect_material_output`: Stages single connection to an allowlisted `EMaterialProperty`.
* `stage_delete_expression`: Stages deletion of existing expression handle.
* `stage_disconnect_input`: Stages disconnection of input pin or material output.
* `stage_set_expression_properties`: Stages parameter or constant property updates.
* `stage_move_expression`: Stages 2D editor coordinate move.
* `stage_add_comment`: Stages comment box creation.
* `stage_set_material_properties`: Stages blend mode, shading model, two-sided, or clip value.
* `stage_arrange_material_graph`: Auto-computes and stages non-destructive graph layout moves.

### 3.3 Commit Gate and Validation
* **`validate_material_edit`:** ([`VFXForgeMaterialEditValidator.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialEditValidator.cpp))
  - Evaluates candidate operations on top of baseline material.
  - Validates pin names, expression types, function pin interfaces, texture references, and duplicate connections.
  - Traverses staged DAG for cycles (`ValidateNoStagedCycles`).
* **`commit_material_edit`:** ([`VFXForgeMaterialEditCommitter.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialEditCommitter.cpp))
  - Requires:
    1. Tool Registry Knowledge Gate (`bRequiresKnowledgeGate = true`).
    2. Approved `MaterialAnalysis` plan (`ValidateCommit`).
    3. `FVFXForgeMaterialEditValidator::Validate` with `bRequireMaterialOutput = true` (requires at least one supported output connected).
  - Transactionally applies mutations inside `GEditor->BeginTransaction`.
  - Triggers shader compilation and verification; rolls back on compilation failure.

---

## 4. Phase 1 Capabilities: `stage_batch_material_graph` and Budget Aliasing

### 4.1 Atomic Batch Staging (`Material.stage_batch_material_graph`)
* **Contract:** Atomically stages arrays of `expressions`, `connections`, `material_outputs`, and `comments` in a single tool call.
* **Discovery Schema:** Array items deep-clone single-op schemas (`StageAddSchema`, `StageConnectSchema`, `StageOutputSchema`, `StageCommentSchema`), stripping `edit_session_id` from properties and required arrays while preserving full item property types, required lists, and descriptions.
* **Batch Bounds:**
  - `expressions`: $\le 128$ items (`maxItems: 128`).
  - `connections`: $\le 256$ items (`maxItems: 256`).
  - `material_outputs`: $\le 32$ items (`maxItems: 32`).
  - `comments`: $\le 32$ items (`maxItems: 32`).
  - Canonical compact UTF-8 payload size limit: $\le 512\text{ KiB}$ ($524{,}288\text{ bytes}$). Evaluates UTF-8 encoded bytes post-parse.
  - Hard aggregate session cap: Session count + candidate count $\le 1024$ operations.
* **Staging Validation Mode:**
  - `FVFXForgeMaterialEditValidator::Validate` introduces optional `bRequireMaterialOutput = true` parameter (default `true` preserves commit callers).
  - Batch staging passes `bRequireMaterialOutput = false`, allowing incrementally staged incomplete subgraphs during staging while strictly enforcing cycle detection, pin existence, alias resolution, and property shape checking.
* **Rollback and Atomicity:**
  - Candidate batch is validated against a provisional copy of session state before modifying `SessionStore`.
  - On any refusal, `SessionStore` is untouched, returning granular `array`, `item_index`, `ref`, and `pin` context.
  - For `UNRESOLVED_SOURCE_REF` and `INVALID_OUTPUT_INDEX`, `ref` reports `SourceRef`.
  - On success, `SessionStore.AddOperations` appends all operations in a single Game-Thread atomic append.
  - All input JSON properties are deep-owned (`FJsonObject::Duplicate`) to prevent caller mutation aliasing.

### 4.2 Material Analysis Budget Aliasing
* **Dual Field Support:**
  - `max_staged_operations` introduced as the preferred semantic alias for `instruction_budget` in `FVFXForgeMaterialPlanStore`.
  - Legacy `instruction_budget` retained and marked deprecated in schemas.
  - Default: `120`. Valid integer range: `[1, 2000]`.
  - Strict JSON type enforcement: accepts finite integral numbers (including `120.0`), strictly rejects strings (e.g. `'120'`) and booleans (`true`).
  - Dual matching values (e.g. `150` and `150`) accepted.
  - Dual conflicting values (e.g. `120` vs `150`) rejected with `BUDGET_FIELD_CONFLICT`.
  - `ToJson` emits both equal fields.
  - `ElectricRadialRing2D` recipe cap preserved at `120`.

### 4.3 Knowledge Gate Inheritance
* Automatically inherits `bRequiresKnowledgeGate = true` in registry definitions.
* With the production Knowledge Gateway validator bound, missing `analysis_id` returns `KNOWLEDGE_GATE_REQUIRED`; missing/stale/draft analysis IDs return `KNOWLEDGE_ANALYSIS_NOT_APPROVED`. Registration alone does not bind a validator; the fixture explicitly binds it for the refusal test.

---

## 5. Explicit Boundaries and Non-Claims

1. **Shader Compilation Type Safety:** Staging validates pin existence, pin names, and expression classes. It does not perform full HLSL compiler type deduction (e.g. `Float2` into `Float3`). Type unification conflicts are caught at the commit compile boundary.
2. **Substrate / Strata Graphs:** Targets standard root material properties defined in `FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable`. Substrate slab multi-layer operators are outside Phase 1 scope.
3. **Asset Immutability:** Batch staging writes zero bytes to package disk files and marks no package dirty; asset mutations occur strictly at `commit_material_edit`.
