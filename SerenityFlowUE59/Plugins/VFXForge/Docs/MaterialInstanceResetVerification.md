> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Material Instance Scoped Parameter Reset Verification

**Date:** 2026-10-08  
**Task ID:** `FORGE-MATERIAL-RESET-CLOSE-01`  
**Target:** Unreal Engine 5.8.3 (`ExampleProject`)  
**State:** `build_and_automation_verified` by Codex on 2026-10-08. Worker source-only statements below are historical provenance; current execution evidence is recorded in section 6.

---

## 1. Engine Declarations & Native Citations

Analysis and implementation verified against UE 5.8.3 native sources:
- **`UMaterialInstance::PostEditChangeProperty`** ([`MaterialInstance.cpp:4787-4851`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Source/Runtime/Engine/Private/Materials/MaterialInstance.cpp#L4787-L4851)):
  - Calls `InitResources()` (line 4817), which delegates to `GameThread_InitMIParameters()` (lines 915–1025) and subsequently `FMaterialInstanceRenderProxy::InitMIParameters()` (lines 535–576) on the render proxy.
  - Calls `UpdateStaticPermutation()` (line 4830), recaches uniform expressions via `RecacheMaterialInstanceUniformExpressions(this, false)` (line 4835), and updates cached material data `UpdateCachedData()` (line 4850).
  - **Shader Work & Cost:** Shader compilation and pipeline cache costs remain unmeasured; there is no guarantee of zero shader work because `PostEditChangeProperty` invokes `UpdateStaticPermutation()` and `RecacheMaterialInstanceUniformExpressions(this, false)`.
- **`UMaterialInstanceConstant::PostEditChangeProperty`** ([`MaterialInstanceConstant.cpp:70-75`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Source/Runtime/Engine/Private/Materials/MaterialInstanceConstant.cpp#L70-L75)):
  - Calls `Super::PostEditChangeProperty(PropertyChangedEvent)`, then updates `ParameterStateId = FGuid::NewGuid();` (`#if WITH_EDITORONLY_DATA`).
- **`UMaterialInstance::ClearParameterValuesInternal`** (`MaterialInstance.cpp:4551-4604`):
  - Resets transient texture resources, clears render-thread resource arrays, and issues notification broadcasts. (The prior "raw arrays without side tables" overclaim has been retracted).
- **Parameter Harvesting in `GatherParameterInfo`** ([`VFXForgeMaterialInstanceOperations.cpp:158-169`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialInstanceOperations.cpp#L158-L169)):
  - Calls exact native methods: `Instance.GetAllScalarParameterInfo(Scalars, Ids)`, `Instance.GetAllVectorParameterInfo(Vectors, Ids)`, `Instance.GetAllTextureParameterInfo(Textures, Ids)`. Note that caller does not use `GetAllParametersOfType`.
- **Rollback Boundaries:**
  - Pre-flight rejection in `ResolveResetEntries` avoids mutation entirely for malformed inputs.
  - Save-failure handling restores in-memory parameter arrays, invokes `PostEditChange()`, restores the dirty flag and cancels the transaction. It does NOT guarantee rollback of partial disk writes or restoration of `ParameterStateId` in memory.

---

## 2. Changed Files Inventory

### Retained Baselines (Do Not Overwrite)
- Initial milestone baseline: [`Saved/ForgeCoordination/MaterialScopedResetBaseline_20261008/`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/MaterialScopedResetBaseline_20261008/)
- Pre-close repair snapshot: [`Saved/ForgeCoordination/MaterialResetPreClose_20261008/`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/MaterialResetPreClose_20261008/)

### Current Repair Changes
1. [`Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialInstanceResetTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialInstanceResetTests.cpp):
   - Changed both clean and dirty no-op tests to use `save_asset: false` against `/Game` scratch fixtures.
   - Made no-op tests fail-closed on `Result.IsValid()` and `Result->GetBoolField(TEXT("success"))` instead of skipping assertions.
   - Added `REFUSAL 4`: late-invalid reset request containing a valid first overridden `Roughness` item and a second malformed item with an unrecognized field (`unknown_field`). Asserts `INVALID_ARGUMENT` via `HasOnlyFields` and validates zero mutation across `ScalarParameterValues` (info, value, GUID), `VectorParameterValues`, `TextureParameterValues`, `Package->IsDirty()`, and `ParameterStateId`.
   - Snapshotted `ExtraScalar` exact value and `ExpressionGUID` before reset, and verified preservation in both JSON inspect output and direct `ChildInstance->ScalarParameterValues` memory array.
   - Added floating-point tolerance check `FMath::IsNearlyEqual(static_cast<float>(RoughnessEffective), 0.7f, 1e-4f)` for JSON double vs float readback.
   - Ensured fail-closed validity checks across all refusal tests.
2. [`Plugins/VFXForge/Docs/MaterialInstanceResetVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/MaterialInstanceResetVerification.md):
   - Updated documentation with accurate native engine citations, actual fixture parameter values, corrected rollback boundaries, unmeasured shader work disclosure, and runner `-abslog` flag.
3. **Production Sources Untouched:**
   - Production operations ([`VFXForgeMaterialInstanceOperations.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialInstanceOperations.cpp)) and toolset registration ([`VFXForgeMaterialInstanceToolset.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialInstanceToolset.cpp)) remained completely untouched in this repair turn.

---

## 3. Automation Test Selectors & Actual Fixture Values

### Authored Test Selectors
1. **`VFXForge.MaterialInstance.ScopedResetParameters`**:
   - Multi-tier inheritance hierarchy: `Root M -> Parent MIC -> Child MIC`.
   - Actual fixture parameters:
     - `Roughness`: Root 0.5f, Parent 0.7f, Child 0.9f $\to$ reset reverts to Parent's 0.7f (`is_overridden_in_instance = false`, evaluated with float tolerance).
     - `BaseColor`: Root (1,0,0,1), Parent (0,0,1,1), Child (0,1,0,1) $\to$ reset reverts to Parent's (0,0,1,1) (`is_overridden_in_instance = false`).
     - `DefaultMap`: Root EngineTexture (`/Engine/EngineResources/DefaultTexture.DefaultTexture`), Parent EngineTexture, Child nullptr $\to$ reset reverts to Parent's EngineTexture path (`is_overridden_in_instance = false`).
     - `ExtraScalar`: Root 10.0f, Child 3.0f $\to$ preserved at 3.0f (`is_overridden_in_instance = true`), verified with identical `ParameterValue` and `ExpressionGUID` in memory array.
     - `AnotherScalar`: Root 20.0f, Child set to 20.0f $\to$ establishes local override at 20.0f per legacy equal-to-parent write semantics (`is_overridden_in_instance = true`).
   - Metrics: `reset_changed_count = 3`, `scalar_changed_count = 1`, `reset_changed_names = ["Roughness", "BaseColor", "DefaultMap"]`.
   - `save_asset: false`.
2. **`VFXForge.MaterialInstance.ScopedResetNoOpAndRefusals`**:
   - Clean no-op (`save_asset: false`): zero writes and zero local overrides on clean package $\to$ fails-closed, verifies `reset_changed_count == 0`, `saved == false`, `package_dirty == false`, `Package->IsDirty() == false`, and `ParameterStateId` invariant.
   - Dirty no-op (`save_asset: false`): zero writes and zero local overrides on dirty package $\to$ fails-closed, verifies `reset_changed_count == 0`, `saved == false`, `package_dirty == true`, `Package->IsDirty() == true`, and `ParameterStateId` invariant.
   - Refusal 1: Duplicate reset item (`DUPLICATE_PARAMETER`).
   - Refusal 2: Absent parameter name (`PARAMETER_NOT_FOUND`).
   - Refusal 3: Invalid type `static_switch` (`INVALID_ARGUMENT`).
   - Refusal 4 (Late-invalid): First item valid overridden `Roughness`, second item malformed with unknown field `unknown_field` $\to$ fails with `INVALID_ARGUMENT`, verifies zero mutation across all parameter arrays, dirty flag, and `ParameterStateId`.
   - Refusal 5: Conflicting set and reset on same identity (`CONFLICTING_PARAMETER_OPERATION`) $\to$ fails, verifies `Roughness` override remains unchanged at 0.9f.

### Post-Editor Closure Runner Command
```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\01_Work_Projects\ExampleProject\ExampleProject.uproject" /Engine/Maps/Entry -d3d12 -RenderOffScreen -Unattended -NoSplash -NoSound -NoP4 '-ExecCmds=Automation RunTests VFXForge.MaterialInstance.ScopedReset' '-TestExit=Automation Test Queue Empty' '-ReportExportPath=D:\01_Work_Projects\ExampleProject\Saved\Automation\ForgeMaterialInstanceReset_20261008' '-abslog=D:\01_Work_Projects\ExampleProject\Saved\Logs\ForgeMaterialInstanceReset_20261008.log'
```

---

## 4. Residual Risks & Branch Disclosures

1. **State:** `source_ready` (build and automation execution pending). Editor was previously closed; editor status not re-queried or launched in this turn. No build, asset saves, or automation tests executed.
2. **PostEditChange Overhead:** `PostEditChangeProperty` invokes `UpdateStaticPermutation()` and `RecacheMaterialInstanceUniformExpressions(this, false)`. Shader compilation and pipeline cache costs remain unmeasured, with no zero shader-work guarantee.
3. **Rollback Boundaries:** In-memory array snapshot restore and `Transaction.Cancel()` protect memory and undo history; partial on-disk writes during `SavePackages` cannot be undone by transaction cancellation.
4. **Honest Branch Disclosures:**
   - No new runtime proof of non-finite input rejection was added in this reset milestone.
   - `save_asset: true` no-op branch remains source-reviewed only and unexecuted in automation.

---

## 5. Codex Queue Callback Receipt

- **Thread ID:** `01a0b363-a605-7f23-8226-8565b17b25d0`
- **Command:** `codex queue --thread 01a0b363-a605-7f23-8226-8565b17b25d0 --message 'FORGE-MATERIAL-RESET-CLOSE-01 status source_ready report Plugins/VFXForge/Docs/MaterialInstanceResetVerification.md'`
- **Exit Code:** 0
- **Message UUID:** `01a119d7-907a-73b1-a9f1-3e2ec1572024`

## 6. Independent lead execution — 2026-10-08

- Exact target: UE 5.8.3 CL58210709, ExampleProject. CIM showed no
  Unreal Editor process before each build/test launch. Owned unattended
  processes exited normally with exit code 0; no forced termination.
- Full Editor build: 6/6 actions, succeeded, 9.21s UBA / 12.25s total.
  Log: `Saved/Logs/ForgeMaterialResetBuild_20261008_Lead01.log`.
- Targeted registry automation: 4/4 PASS (3 clean, 1 warning-bearing),
  0 errors/failed/notRun/inProcess, 0.050907s engine test duration.
  Both ScopedReset tests are clean PASS; ParameterDiscovery emits the
  expected missing-object warning for MI_NonExistent_9999.
  Report: `Saved/Automation/ForgeMaterialResetTargets_20261008_Lead01/index.json`.
  Log: `Saved/Logs/ForgeMaterialResetTargets_20261008_Lead01.log`.
- Material Phase1 and focused regression: 31/31 PASS (28 clean,
  3 warning-bearing, 4 expected missing-object warning events), 0 errors,
  failed/notRun/inProcess 0, 1.614481s engine test duration.
  Report: `Saved/Automation/ForgeMaterialResetRegression_20261008_Lead01/index.json`.
  Log: `Saved/Logs/ForgeMaterialResetRegression_20261008_Lead01.log`.
- All five protected SHA256 hashes match today's baseline in
  `MaterialImplementationPlan.md`; Content file count remains 4672.
- Verified scope: unsaved global scalar/vector/texture inheritance reset,
  unrelated scalar value/GUID preservation, disjoint equal-effective write,
  clean/dirty no-op state preservation and preflight refusals. The late-invalid
  fixture compares scalar name/value/GUID; vector and texture arrays are
  empty and checked by count. It is not general nonempty-array rollback proof.
- Remaining non-claims: external HTTP reset execution, disk-save/reset
  persistence, save failure rollback, layered identity refusal runtime,
  rendered material response and performance are not verified by these tests.
  All fixture requests use save_asset:false; the true no-op branch remains
  source-reviewed only. Engine startup warnings are not counted as test-clean
  evidence or hidden by the clean compiler result.

---

## 7. Diagnostic Teardown Barrier Experiment (rejected)

- **Date:** 2026-10-08
- **Diagnostic Hypothesis:** Inter-test RenderThread null access violations during suite execution following `ScopedResetParameters` may stem from in-flight asynchronous shader map compilation or deferred render proxy parent fences completing against scratch `UMaterial` and `UMaterialInstanceConstant` assets after they have been renamed to `GetTransientPackage()` and marked garbage.
- **Native Engine Citations:**
  - **`FShaderCompilingManager::FinishAllCompilation`** ([`ShaderCompiler.cpp:2827-2862`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Source/Runtime/Engine/Private/ShaderCompiler/ShaderCompiler.cpp#L2827-L2862)):
    Synchronizes all pending shader map compilation jobs on the Game Thread (`BlockOnAllShaderMapCompletion`, `ProcessCompiledShaderMaps`), preventing deferred shader map delivery from dispatching to RenderThread tasks after asset lifetime has ended.
  - **`FMaterialInstanceRenderProxy::SetParent`** ([`MaterialInstance.cpp:485-507`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Source/Runtime/Engine/Private/Materials/MaterialInstance.cpp#L485-L507)):
    Enqueues `InitMaterialInstanceResource` on the RenderThread (`RenderProxy->Parent = ParentMaterialInterface`) and initializes `OldParent->ParentRefFence.BeginFence()` to protect prior parent pointers during render thread transitions.
- **Historical test-only barrier:**
  - Added `#include "ShaderCompiler.h"` and `#include "RenderingThread.h"` to [`VFXForgeMaterialInstanceResetTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialInstanceResetTests.cpp).
  - In `~FResetFixtureScope()`, invoked `GShaderCompilingManager->FinishAllCompilation()` and `FlushRenderingCommands()` prior to the reverse asset discard loop as a test-only barrier to drain pending background compilation and flush rendering queues before marking scratch hierarchy objects as garbage.
  - This change is an isolated test fixture barrier for causal discrimination and leaves production reset operations and asset hierarchies untouched.

- **Codex execution:** `Saved/Logs/ForgeMaterialResetFenceBuild_20261008_Lead01.log`, build exit 0, UBA 7.45 s / total 8.66 s. `Saved/Logs/ForgeMaterialResetFenceTarget_20261008_Lead01.log` still crashes with null AV, exit 3, no final index.json. The barrier is insufficient and has been removed from source; no parent detachment or production reset/probe rewrite was attempted.
- **Isolation evidence:** MaterialVisualIteration alone, with ParameterDiscovery, with StaticSwitchParameters, and with ScopedResetNoOpAndRefusals each completes. With both ScopedReset cases it crashes. See the isolation matrix in `MaterialInstanceVisualEvidenceVerification.md`. This narrows the candidate but does not prove a particular native function or root cause; engine symbols are unavailable, so assigning function names to unknown stack offsets is unsupported.

---

## 8. Diagnostic Valid-Texture Fixture Discriminator (FORGE-MATERIAL-RESET-VALID-TEXTURE-SOURCE-01)

- **Date:** 2026-10-08
- **Diagnostic State:** `executed_crash_persists` (The valid-texture substitution does not clear the crash.)
- **Hypothesis & Bounded Scope:** In `ScopedResetParameters`, `ChildInstance` previously assigned a raw C++ `nullptr` texture override to `DefaultMap` before calling `PostEditChange()`. While native null texture packing into `FMaterialInstanceParameterSet::TextureParameters` alone does not establish a causal dereference path, substituting a valid distinct texture (`/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture`) acts as a targeted single-variable discriminator without modifying production code or teardown lifecycles.
- **Fixture Changes:**
  - Loaded `/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture` with fail-closed `TestNotNull` and asserted distinct pointer identity from inherited `DefaultTexture`.
  - Replaced `ChildInstance->SetTextureParameterValueEditorOnly(..., nullptr)` with `WhiteSquareTexture`.
  - Added pre-reset assertion that `ChildInstance->TextureParameterValues` contains the `DefaultMap` override with the distinct texture pointer before reset.
  - Kept all reset tool calls, public JSON inspections, effective value/inheritance assertions, GUID preservations, clean/dirty no-ops, and refusals completely unchanged.
- **Codex verification:** `Saved/Logs/ForgeMaterialResetValidTextureBuild_20261008_Lead02.log`, build exit 0, UBA 9.50 s / total 10.64 s. Lead corrected the new assertion to compare `TObjectPtr::Get()` against a raw pointer. `Saved/Logs/ForgeMaterialResetValidTextureTarget_20261008_Lead01.log` still crashes after CommitAndRollback, null AV, exit 3, no final index. Wider combined rerun was not repeated after this already failing discriminator.

- The old null override is not a sufficient explanation. The valid distinct texture and explicit pre-reset override assertion remain as a stronger normal reset fixture, not a crash fix. No further speculative repairs; native callstack/resource diagnostics are required to determine the exact cause.

