> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Material Instance Parameter Discovery Verification

**Date:** 2026-10-08  
**Task ID:** `FORGE-MATERIAL-INSTANCE-DISCOVERY-REPAIR-01`  
**Target:** Unreal Engine 5.8.3 (`ExampleProject`)  
**State:** `build_and_automation_verified` (see lead execution below; no rendered appearance/performance claim).

## Lead execution — 2026-10-08

UE 19424 closed safely; CIM showed no editors before build. Full UE5.8.3 CL58210709 Editor build succeeded, exit 0, 27 actions, total 26.79s / UBA 23.60s (`Saved/Logs/ForgeMaterialBuild_20261008_Lead01.log`).

`VFXForge.MaterialInstance.ParameterDiscovery` passed (0 test errors, one warning from its intentionally nonexistent `MI_NonExistent_9999` refusal input). Export: `Saved/Automation/ForgeMaterialTargets_20261008_Lead01/index.json`, process exit 0. This executes the DefaultTexture load, inherited scalar/vector/texture readbacks, null-texture expectation, explicit equal-to-parent override distinction, both preservation snapshots and refusal gates. Non-finite/getter-failure branches remain unexercised.

Existing `VFXForge.MaterialInstance.StaticSwitchParameters` regression passed cleanly in `Saved/Automation/ForgeMaterialRegression_20261008_Lead01/index.json` (full focused suite 21/21 passed, four expected missing-object warning events across three other tests). This is a separate existing writer regression, not expanded static-switch discovery coverage.

The source-review sections below describe historical pending state. Current technical evidence is build + in-process public-registry automation; external HTTP MI discovery, rendered quality and performance are not claimed.

---

## 1. Engine Declarations & API Citations

Verified directly against UE 5.8.3 headers (`Engine/Source/Runtime/Engine/Public/Materials/`):
- [`MaterialInterface.h`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Source/Runtime/Engine/Public/Materials/MaterialInterface.h#L1213-L1227):
  - `bool GetScalarParameterValue(const FHashedMaterialParameterInfo& ParameterInfo, float& OutValue, bool bOverriddenOnly = false) const;`
  - `bool GetVectorParameterValue(const FHashedMaterialParameterInfo& ParameterInfo, FLinearColor& OutValue, bool bOverriddenOnly = false) const;`
  - `virtual bool GetTextureParameterValue(const FHashedMaterialParameterInfo& ParameterInfo, class UTexture*& OutValue, bool bOverriddenOnly = false) const;`
- [`MaterialParameters.h`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Source/Runtime/Engine/Public/Materials/MaterialParameters.h#L118-L184):
  - `using FHashedMaterialParameterInfo = FMemoryImageMaterialParameterInfo;`
  - Converting constructor: `FMemoryImageMaterialParameterInfo(const FMaterialParameterInfo& Rhs);`
- Texture Asset Verification:
  - Verified `DefaultTexture.uasset` exists on disk at `C:\Program Files\Epic Games\UE_5.8\Engine\Content\EngineResources\DefaultTexture.uasset`.
  - The fixture attempts object path `/Engine/EngineResources/DefaultTexture.DefaultTexture` using `StaticLoadObject(UTexture::StaticClass(), nullptr, ...)` and requires a non-null result. Actual loading remains unexecuted.

---

## 2. Changed Files & Baseline Snapshots

### Baselines Preserved
- Initial baseline snapshot: [`Saved/ForgeCoordination/MaterialInstanceDiscoveryBaseline_20261008/`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/MaterialInstanceDiscoveryBaseline_20261008/)
- Pre-repair candidate snapshot: [`Saved/ForgeCoordination/MaterialInstanceDiscoveryPreRepair_20261008/`](file:///D:/01_Work_Projects/ExampleProject/Saved/ForgeCoordination/MaterialInstanceDiscoveryPreRepair_20261008/)

### Current Repair Changes
1. [`Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialInstanceDiscoveryTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeMaterialInstanceDiscoveryTests.cpp):
   - Fixed source-level shared-pointer API error in `FindParameterEntry`: replaced invalid `(*Obj)->IsValid()` with `Obj->IsValid()` (Obj is a pointer to a shared pointer). Compiler verification remains pending.
   - Added `FDiscoveryFixtureScope` RAII struct ensuring fail-closed cleanup of tracked scratch assets on any early return or test termination.
   - Guarded every setup prerequisite, tool execution result, JSON object, and array element before dereferencing.
   - Added `FMIStateSnapshot` comparison of scalar, vector, texture, and static switch local override arrays (including ExpressionGUIDs) on Parent and Child before/after BOTH inspect phases, plus dirty-flag checks on Root, Parent, and Child. Root graph/expression state is not snapshotted; the static-switch arrays are empty in this fixture.
   - Added positive non-null engine texture readback for `/Engine/EngineResources/DefaultTexture.DefaultTexture` alongside the unassigned nullptr texture case.
   - Maintained same-as-parent override test (`Roughness` 0.8f on child marked `is_overridden_in_instance = true`).
   - Validated legacy fields and refusal error contracts (`ASSET_TYPE_MISMATCH`, `ASSET_NOT_FOUND`, `INVALID_ARGUMENT`).
2. Production code (`VFXForgeMaterialInstanceOperations.cpp`, `VFXForgeMaterialInstanceToolset.cpp`), Phase 1 sources, and legacy tests remained completely untouched during this repair turn.

---

## 3. Verification Details & Test Execution Command

- **Test Selector:** `VFXForge.MaterialInstance.ParameterDiscovery`
- **Execution Mechanism:** Executes via public `Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("inspect_material_instance"), Input, Result)`.
- **Established Execution Command (Post-Editor Closure):**
  ```powershell
  & "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\01_Work_Projects\ExampleProject\ExampleProject.uproject" /Engine/Maps/Entry -d3d12 -RenderOffScreen -Unattended -NoSplash -NoSound -NoP4 '-ExecCmds=Automation RunTests VFXForge.MaterialInstance.ParameterDiscovery' '-TestExit=Automation Test Queue Empty' '-ReportExportPath=D:\01_Work_Projects\ExampleProject\Saved\Automation\ForgeMaterialInstanceDiscovery_20261008' '-log=D:\01_Work_Projects\ExampleProject\Saved\Logs\ForgeMaterialInstanceDiscovery_20261008.log'
  ```

---

## 4. Residual Risks & Branch Disclosures

1. **State:** `source_reviewed_execution_pending`. Unreal Editor (PID `19424`) remains open. Zero builds, asset writes, or test runs executed for this milestone.
2. **PostEditChange Compilation:** Calling `PostEditChange()` on materials during automation setup in UE 5.8 may request background shader compilations.
3. **Honest Branch Disclosures:**
   - Non-finite numeric handling (`!FMath::IsFinite`) exists in source but is not exercised by the well-formed fixture. It is not compiler-verified yet.
   - Native getter failure handling (`bResolved == false`) exists in source but is not exercised by this fixture. The null-texture expectation is authored, not a runtime PASS.

---

## 5. Codex Queue Callback Receipt

- **Thread ID:** `01a0b363-a605-7f23-8226-8565b17b25d0`
- **Command:** `codex queue --thread 01a0b363-a605-7f23-8226-8565b17b25d0 --message 'FORGE-MATERIAL-INSTANCE-DISCOVERY-REPAIR-01 status source_ready report Plugins/VFXForge/Docs/MaterialInstanceDiscoveryVerification.md'`
- **Exit Code:** 0
- **Message UUID:** `01a1198b-ea59-7ca0-91a0-7390c457a707`

## 6. Independent Codex source review

Reviewed the bound handoff `041191d6f8f0`, full repaired test and production diff. Codex added shared-pointer validity guards before indexed JSON dereferences, explicit post-override texture-presence assertions, and texture-name ordering assertions. Corrected the source/runtime wording above. Production implementation and writers were not changed by this closure.

Current status: `source_reviewed_execution_pending`. No build, automation execution, runtime texture load, visual review or performance verification has been established. Editor PID 19424 was still alive at review time.

Codex recomputed SHA-256 for the three protected project assets and two retained roundtrip fixtures: all five matched the current 2026-10-08 baseline. Content file count remained 4672. This is not a hash comparison of every Content file.
