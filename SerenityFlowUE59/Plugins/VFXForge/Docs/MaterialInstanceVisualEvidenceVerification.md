> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Material Instance Visual Evidence & Asset Probe Verification

**Date:** 2026-10-08  
**Task ID:** `FORGE-MATERIAL-CLOSURE-REPAIR-01`  
**Target:** Unreal Engine 5.8.3 (`ExampleProject`)  
**State:** `http_probe_verified_combined_regression_open` (Rebuilt probe passed actual HTTP and targeted registry tests. Combined rendering regression still crashes; see sections 7 and the isolation matrix.)

---

## 1. Engine Declarations & Native Citations

Analysis and implementation verified against UE 5.8.3 native sources:
- **`FStaticMeshThumbnailScene` & Offscreen Probe Rendering** ([`ThumbnailHelpers.h / StaticMeshThumbnailScene.h`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Source/Editor/UnrealEd/Public/ThumbnailHelpers.h)):
  - Factored a single shared offscreen rendering core `RenderStaticMeshThumbnailProbe` in [`FVFXForgeVisualProbeOperations`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeVisualProbeOperations.cpp).
  - Uses `ThumbnailScene.SetOverrideMaterials(OverrideMaterials)` across all mesh material sections to render deterministic offscreen preview frames on a preview mesh (defaulting to `/Engine/BasicShapes/Sphere.Sphere`).
  - Offscreen render target readback extracts BGRA8 pixel buffers, calculates MD5 hashes, mean luminance, and saves uncompressed/compressed PNG artifacts to `Saved/VFXForge/MaterialProbes`.
  - **Null-RHI Context Guard:** Added asset-only guard `!FApp::CanEverRender() || GUsingNullRHI` returning `VISUAL_PROBE_RENDER_CONTEXT_UNAVAILABLE` to fail closed when run in headless environments lacking active RHI rendering.
  - **Granular Package Dirty Tracking:** Asset probe explicitly tracks and returns granular package dirty states (`material_package_dirty_before/after`, `mesh_package_dirty_before/after`) alongside composite `package_dirty_before/after` to prevent cross-package dirty masking.
  - **Background Disclosure:** Offscreen preview scene renders against a default grey background `(0.20, 0.22, 0.25)`. Consequently, `non_black_pixel_ratio` is an offscreen thumbnail metric rather than conclusive proof of object response. Deterministic central ROI analysis is required to verify actual rendered object changes.
- **`visual_verification_scope` Disclosure:**
  - Structured probe metadata explicitly includes `visual_verification_scope = "offscreen material preview; not final in-level appearance or GPU timing"` to clarify that thumbnail rendering does not evaluate in-level lighting, post-processing, scene exposure, or runtime GPU execution latency.
- **`UMaterialEditingLibrary::GetStatistics` & `FVFXForgeMaterialInspection::GetShaderStats`** ([`MaterialEditingLibrary.h`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Source/Editor/UnrealEd/Public/MaterialEditingLibrary.h), [`VFXForgeMaterialInspection.cpp:700-760`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialInspection.cpp#L700-L760)):
  - Compiles material/instance for the editor shader platform (`GMaxRHIShaderPlatform`) and retrieves shader map stats (`pixel_shader_instructions`, `vertex_shader_instructions`, `samplers`, `compile_errors`).
  - Instruction counts represent the Material Editor compile stats proxy, not a GPU execution timing measurement. `UMaterialEditingLibrary::GetStatistics` does not guarantee asynchronous shader map compilation completion; automation tests must explicitly synchronize via `GShaderCompilingManager->FinishAllCompilation()` and verify `Resource->IsGameThreadShaderMapComplete()`.
- **Fail-Closed Validation Precedence:**
  - `ProbeMaterialAsset` reorders validation so all pure JSON syntax checks (`HasOnlyVPFields`, `asset_path` format, `image_size` bounds `[128, 1024]`, `filename_stem` regex `^[A-Za-z0-9_-]+$`, `preview_mesh` non-empty) execute and fail closed with `VISUAL_PROBE_INVALID_ARGUMENT` *before* attempting `StaticLoadObject`.
  - Rejects `UMaterialInstanceDynamic` (`UNSUPPORTED_MATERIAL_TYPE`), nonexistent assets (`MATERIAL_NOT_FOUND`), and non-surface material domains (`UNSUPPORTED_MATERIAL_DOMAIN` for domains other than `MD_Surface`).
  - Asserts package dirty invariance: `material_package_dirty_before == material_package_dirty_after` and `mesh_package_dirty_before == mesh_package_dirty_after`. The probe does not invoke `Modify()`, `PostEditChange()`, or save assets.
  - Permits `analysis_id` in `AllowedFields` strictly for Knowledge Gate correlation; arbitrary unknown fields remain rejected fail-closed with `VISUAL_PROBE_INVALID_ARGUMENT`.

---

## 2. Changed Files Inventory

### Retained Baselines (Do Not Overwrite)
- Initial milestone baseline: [`Saved/ForgeCoordination/MaterialAssetProbeBaseline_20261008/`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/MaterialAssetProbeBaseline_20261008/)
- Pre-repair snapshot: [`Saved/ForgeCoordination/MaterialAssetProbePreRepair_20261008/`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/MaterialAssetProbePreRepair_20261008/)
- Closure repair baseline: [`Saved/ForgeCoordination/MaterialClosureRepairBaseline_20261008/`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/MaterialClosureRepairBaseline_20261008/)

### Closure Repair Changes
1. [`Plugins/VFXForge/Source/VFXForge/Private/VFXForgeVisualProbeOperations.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeVisualProbeOperations.cpp):
   - Added `TEXT("analysis_id")` to `AllowedFields` in `FVFXForgeVisualProbeOperations::ProbeMaterialAsset`. Arbitrary unknown fields remain rejected. No output echo requirement added.
2. [`Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialInstanceVisualEvidenceTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialInstanceVisualEvidenceTests.cpp):
   - Added `FVFXForgeMaterialInstanceKnowledgeGateRegistryTest` (`"VFXForge.MaterialInstance.KnowledgeGateRegistryValidation"`):
     - Binds a delegate `FVFXForgeKnowledgeGateValidator` to `FVFXForgeToolRegistry`.
     - Validates missing token rejection (`KNOWLEDGE_GATE_TOKEN_MISSING`) before handler execution.
     - Validates invalid token rejection (`KNOWLEDGE_GATE_TOKEN_INVALID`) before handler execution.
     - Confirms validator receives expected `ToolsetName` (`MaterialInstance`) and `ToolName` (`capture_material_probe`).
     - Verifies valid token with arbitrary extra unknown argument passes the gate but is rejected by the handler with `VISUAL_PROBE_INVALID_ARGUMENT`.
     - Verifies valid token on existing render fixture passes gate and executes visual probe successfully.
3. [`Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialVisualIterationIntegrationTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialVisualIterationIntegrationTests.cpp):
   - Added `#include "RenderingThread.h"`.
   - Updated `CleanupActor` in legacy `CommitAndRollback` test to explicitly call `Component->UnregisterComponent()`, `Actor->Destroy()`, and synchronous `FlushRenderingCommands()` to prevent deferred render proxy access races during test progression. No production `IterateLiveMaterialVisual` flush changes made.
4. [`Plugins/VFXForge/Docs/MaterialInstanceVisualEvidenceVerification.md`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Docs/MaterialInstanceVisualEvidenceVerification.md):
   - Corrected crash description to state access violation occurred after `CommitAndRollback` completed `Result={Success}`.
   - Clarified that the render proxy teardown cause remains an unproven working hypothesis.
   - Recorded pending verification status.

### Production Constraints Maintained
- Production operations setter ([`VFXForgeMaterialInstanceOperations.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeMaterialInstanceOperations.cpp)) left completely untouched.
- Existing tests left untouched.
- No build commands, Unreal Editor execution, live asset saves, or `.uasset` disk creation.

---

## 3. Automation Test Selectors & Actual Fixture Values

### Authored Test Selectors
1. **`VFXForge.MaterialInstance.VisualEvidenceAndShaderStats`**:
   - Hierarchy: Unsaved owned `Root M -> Child MIC` under `/Game/_VFXForge_QA_Scratch/`.
   - Shading model: `MSM_Unlit`.
   - Node setup: `Intensity` (Scalar parameter, default 1.0f) multiplied with `Tint` (Vector parameter, default pure Red `(1,0,0,1)`) wired to `MP_EmissiveColor`.
   - Child MIC inherits from Root Material without overrides.
   - Shader compiler sync: `GShaderCompilingManager->FinishAllCompilation()` followed by assertions on `RootResource->IsGameThreadShaderMapComplete()` and `RootResource->GetCompileErrors().Num() == 0`.
   - Stability control: Captures Baseline A and Baseline B consecutively. Decodes PNGs and verifies central 25% ROI mean color difference $|C_A - C_B| < 3.0$ across all channels with Red dominance ($C_A.R > C_A.G + 40$).
   - Shader stats: Queries `Material.get_material_shader_stats` on Child MIC. Confirms `compile_errors` array exists and contains 0 errors. Records platform and instruction counts (logging explicitly if $\le 0$).
   - Mutation: Calls `MaterialInstance.set_material_instance_parameters` (`save_asset: false`) setting `Tint` = Green `(0,1,0,1)` and `Intensity` = 2.0. Verifies `ChildPackage->IsDirty() == true`.
   - Capture C (Mutated): Decodes PNG and verifies central ROI Green dominance ($C_C.G > C_A.G + 40$, $C_C.R < C_A.R - 40$).
   - Reset: Calls `MaterialInstance.set_material_instance_parameters` (`save_asset: false`) with `reset_parameters` for `Tint` (vector) and `Intensity` (scalar). Verifies `ChildPackage->IsDirty() == true`.
   - Capture D (Reset): Decodes PNG and verifies central ROI Red restoration ($C_D.R > C_D.G + 40$, $|C_D.R - C_A.R| < 10.0$, $|C_D.G - C_A.G| < 10.0$, $|C_D.B - C_A.B| < 10.0$).
   - Package dirty invariance: Asserts `material_package_dirty_before == material_package_dirty_after` and `mesh_package_dirty_before == mesh_package_dirty_after` across every probe call.
   - Artifact logging: Emits full RGB values and paths for ROI A, B, C, D via `AddInfo`. Retains PNG artifacts on disk for inspection.
2. **`VFXForge.MaterialInstance.VisualProbeValidationRefusals`**:
   - Rejection of missing/empty `asset_path` (`VISUAL_PROBE_INVALID_ARGUMENT`).
   - Rejection of out-of-bounds `image_size` 127 and 1025 (`VISUAL_PROBE_INVALID_ARGUMENT`) before asset lookup.
   - Rejection of unsafe `filename_stem` containing `../` path traversal or whitespace (`VISUAL_PROBE_INVALID_ARGUMENT`) before asset lookup.
   - Rejection of unrecognized extra fields (`VISUAL_PROBE_INVALID_ARGUMENT`).
   - Rejection of nonexistent material asset paths (`MATERIAL_NOT_FOUND`).
   - Rejection of non-surface material domains (`MD_PostProcess` -> `UNSUPPORTED_MATERIAL_DOMAIN`).

### Post-Editor Closure Runner Command
```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\01_Work_Projects\ExampleProject\ExampleProject.uproject" /Engine/Maps/Entry -d3d12 -RenderOffScreen -Unattended -NoSplash -NoSound -NoP4 '-ExecCmds=Automation RunTests VFXForge.MaterialInstance.Visual' '-TestExit=Automation Test Queue Empty' '-ReportExportPath=D:\01_Work_Projects\ExampleProject\Saved\Automation\ForgeMaterialInstanceVisualEvidence_20261008' '-abslog=D:\01_Work_Projects\ExampleProject\Saved\Logs\ForgeMaterialInstanceVisualEvidence_20261008.log'
```

---

## 4. Residual Risks & Branch Disclosures

1. **State:** Worker source-only delivery is historical. Codex execution evidence is below; combined regression closure remains unresolved.
2. **Offscreen Probe Scope:** Thumbnail scene rendering on a preview mesh does not evaluate in-level lighting, post-process volumes, scene exposure, or runtime GPU draw latency.
3. **Compile Stats vs GPU Timing:** `Material.get_material_shader_stats` reports compiler statistics from `UMaterialEditingLibrary::GetStatistics`, which represents an editor compilation proxy and not a runtime GPU measurement.
4. **Scene Background Invariance:** Grey scene background `(0.20, 0.22, 0.25)` contributes to `non_black_pixel_ratio`; test assertions rely strictly on central ROI image difference to evaluate the material subject.
5. **In-Memory Dirty Packages:** In-memory `ChildPackage` is legitimately dirtied by parameter setter/reset operations (`PostEditChange()`); the probe preserves this dirty state without introducing further modifications.

---

## 5. Codex Queue Callback Receipt

- **Thread ID:** `01a0b363-a605-7f23-8226-8565b17b25d0`
- **Command:** `codex queue --thread 01a0b363-a605-7f23-8226-8565b17b25d0 --message 'FORGE-MATERIAL-ASSET-PROBE-REPAIR-01 status source_ready report Plugins/VFXForge/Docs/MaterialInstanceVisualEvidenceVerification.md'`
- **Exit Code:** 0
- **Message UUID:** `01a11a1e-7c53-7ce0-a60c-a84b536bbd2c`

## 6. Independent Codex execution and image review

- Build: `Saved/Logs/ForgeMaterialAssetProbeBuild_20261008_Lead01.log`, exit 0, 14/14 actions, UBA 12.31 s, total 15.30 s.
- Targets: `Saved/Automation/ForgeMaterialAssetProbe_20261008_Lead01/index.json`, 2/2 Success, exit 0. One test has an expected missing-asset warning; render response test is clean.
- Codex opened all four retained 256x256 PNGs in `Saved/VFXForge/MaterialProbes/`, suffix `F7DDAC4C4DF5F8AC85F03BA0DBC349A9_20261008_130743.png`. BaselineA/B visibly show red; Mutated shows green; ResetRecaptured returns to red. This is a simple tool response fixture, not an artistic quality assessment.
- Central ROI RGB: A/B/D = (234.29, 0.09, 7.76); C = (78.69, 248.98, 33.37). Tint and Intensity change together; no isolated scalar-only response claim.
- Shader stats: PCD3D_SM6, pixel instructions 95, vertex instructions 148; not measured GPU cost.
- Combined regression: `Saved/Logs/ForgeMaterialAssetProbeRegression_20261008_Lead01.log`, exit 1, access violation in Engine/RenderCore *after* `VFXForge.MaterialVisualIteration.CommitAndRollback` completed `Result={Success}` (log line 2480) and before/during `InputValidation` (log line 2486). Thirty earlier test completions were logged, but no final index.json was exported. Not a completed suite PASS.
- Deferred teardown hypothesis: The root cause that asynchronous scene proxy / primitive teardown raced against subsequent test execution without a synchronous render flush remains a working hypothesis awaiting test suite verification; native `Component->UnregisterComponent()`, `Actor->Destroy()`, and `FlushRenderingCommands()` were added to the test fixture teardown only.
- Isolated legacy test: `Saved/Automation/ForgeMaterialLegacyProbeIsolated_20261008_Lead01/index.json`, CommitAndRollback 1/1 Success, zero warnings/errors, exit 0, 0.21438 s. Combined-run failure remains unresolved; a production regression versus pre-existing test-order issue is not yet established.
- Five protected SHA-256 hashes match current baseline (L_VFX = D6ACAB3D...). Content count is 4673, not earlier 4672. Newest file `Content/VFXTest/Materials/Tests/M_Test_Interp.uasset` is timestamped 2026-10-08 12:41:30, before these runs. Preserve unrelated work; no whole-Content byte-invariance claim.
- Owned runners exited; no UnrealEditor/UnrealEditor-Cmd remained at post-run check. No human Editor forcibly closed.
- External HTTP payload-to-image proof and combined regression closure remain pending. No final FX appearance, texture/static-switch response or performance claim.

## 7. Independent HTTP closure and remaining crash — 2026-10-08

- Build succeeded: `Saved/Logs/ForgeMaterialClosureBuild_20261008_Lead04.log`, exit 0.
- Targets: `Saved/Automation/ForgeMaterialClosureTargets_20261008_Lead02/index.json`, 14 passed, zero failed; KnowledgeGateRegistryValidation and VisualEvidenceAndShaderStats passed without warnings. ValidationRefusals has the expected missing-asset warning.
- Before repair, real HTTP rejected its required `analysis_id` as an unknown field: `Saved/ForgeCoordination/MaterialFeedbackHttpBeforeRepair_20261008.json`. The repair adds only that field to the probe allowlist and retains registry safety checks and unknown-field rejection.
- After repair, real HTTP passed: `Saved/ForgeCoordination/MaterialFeedbackHttpFixed_20261008.json`, PID 23484, server instance `81D0CF1A4BDCFD3DB01238AE5B7D6B23`, verified target project and engine 5.8.3. Missing analysis refused; approved analysis passed; unrelated extra field refused.
- Actual PNG opened by Codex: `Saved/VFXForge/MaterialProbes/closure_http_material_20261008_202052.png`, 256x256, visible checker sphere. PNG signature/dimensions, byte count and MD5 receipt verified; SHA256 `10710587C5CAF4F0265A25606E8CEE64F0CC3E676AB1E81383A48F08F987D155`. Material and mesh dirty flags preserved. Thumbnail proof only, not final scene quality or GPU performance.
- Combined regression still crashes after test-only actor cleanup changes: `Saved/Logs/ForgeMaterialClosureRegression_20261008_Lead01.log`, exit 3, AV `0x22adb`, no index.json. Actor cleanup alone is therefore insufficient; the proposed cause is not established.
- Isolated MaterialVisualIteration group: `Saved/Automation/ForgeMaterialCrashIsolationPair_20261008_Lead01/index.json`, 3/3 clean pass, exit 0. This narrows the issue to interaction with preceding tests or timing; it does not clear the combined regression.
- Current protected baseline (taken before this turn's tests) preserved: five hashes match; L_VFX is `BCABC5CF1592A21D260D88E5D72E3F79D6513856A4DF8559CA4679696E4C1674`, Content count 4675. Earlier counts/hashes above are historical and must not overwrite the user's later work.

### Crash isolation (not a regression acceptance)

| Preceding group + MaterialVisualIteration | Outcome | Retained report/log prefix |
| --- | --- | --- |
| None | 3/3 clean pass | ForgeMaterialCrashIsolationPair_20261008_Lead01 |
| StaticSwitchParameters | 4/4 clean pass | ForgeMaterialCrashIsolationStatic_20261008_Lead01 |
| ParameterDiscovery | 4/4 pass, expected missing-asset warning | ForgeMaterialCrashIsolationDiscovery_20261008_Lead01 |
| Discovery + both ScopedReset cases + StaticSwitchParameters | Crash, exit 3, null AV; no index | ForgeMaterialCrashIsolationMI_20261008_Lead01 |
| Both ScopedReset cases | Crash, exit 3, null AV; no index | ForgeMaterialCrashIsolationReset_20261008_Lead01 |
| ScopedResetNoOpAndRefusals only | 4/4 clean pass | ForgeMaterialCrashIsolationResetNoOp_20261008_Lead01 |

Passing reports are under Saved/Automation; crashing logs are under Saved/Logs. These runs narrow the interaction to the non-no-op reset fixture/operation; they do not prove a production reset defect or establish the rendering crash's exact cause. Do not infer selector concatenation specifies test order; retained logs determine actual order.

Compiler-drain plus render-flush experiment also failed: `Saved/Logs/ForgeMaterialResetFenceTarget_20261008_Lead01.log`, exit 3, null AV, no exported index. The ineffective test-only barrier was removed rather than presented as a repair. Combined regression remains open.

Valid distinct texture fixture also failed to clear the crash: `Saved/Logs/ForgeMaterialResetValidTextureTarget_20261008_Lead01.log`, exit 3, null AV, no index. Do not attribute the fault specifically to the old null texture. No further speculative production/teardown changes made.
