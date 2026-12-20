> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Design & Verification Note: Child Literal ViewModel Synchronization (UE 5.8)

## 1. Scope and Core Distinction: VM_VALUE_SYNC vs. SLATE_UI_PENDING

This document specifies the verification strategy for `set_niagara_module_child_literal` against the Niagara Editor's Stack ViewModel hierarchy under UE 5.8.3 (CL 58210709).

### 1.1 Architectural Boundary
- **`VM_VALUE_SYNC` (ViewModel Value Synchronization):**
  - Verifies that the C++ ViewModel instance ([`UNiagaraStackFunctionInput`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/ViewModels/Stack/NiagaraStackFunctionInput.h)) actively synchronizes its internal cached memory ([`UNiagaraStackFunctionInput::GetLocalValueStruct()`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/ViewModels/Stack/NiagaraStackFunctionInput.h#L223)) when `RapidIterationParameters` is mutated by Forge tooling.
  - Driven by the parameter store's multicast delegate (`FNiagaraParameterStore::AddOnChangedHandler` registered at `NiagaraStackFunctionInput.cpp:168`), invoking `OnRapidIterationParametersChanged()` -> `RefreshValues()`.
- **`SLATE_UI_PENDING` (Slate Widget Visual Synchronization):**
  - Represents the visual repainting and tree invalidation of actual Slate UI controls (`SNiagaraStackFunctionInput`, `SNiagaraParameterEditor`).
  - Visible Slate verification requires actual widgets and paint/tick evidence; viewport focus is not established as a prerequisite for value refresh.
  - Headless/automation test environments do not run an interactive Slate UI loop; therefore, immediate visual Slate UI sync remains formally **PENDING** (`SLATE_UI_PENDING`) and is not claimed by headless tooling.

---

## 2. API Export & Lifetime Management Strategy

### 2.1 Engine API Export Audit
- **`FNiagaraSystemViewModel::Cleanup()`:** Declared at [`NiagaraSystemViewModel.h:334`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/ViewModels/NiagaraSystemViewModel.h#L334) without `NIAGARAEDITOR_API`. It cannot be linked directly from external modules.
- **Destructor Export:** The virtual destructor [`~FNiagaraSystemViewModel()`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/ViewModels/NiagaraSystemViewModel.h#L194) is exported with `NIAGARAEDITOR_API`. The native destructor (`NiagaraSystemViewModel.cpp:378`) explicitly invokes `Cleanup()`.
- **Safe RAII Strategy:**
  - Tests manage `FNiagaraSystemViewModel` exclusively via `TSharedPtr<FNiagaraSystemViewModel>`.
  - A scoped RAII guard (`FScopedSystemViewModelReset`) ensures `SystemViewModel.Reset()` is executed before fixture disposal, safely invoking `Cleanup()` to unregister undo handlers, GC roots, and entries in `TNiagaraViewModelManager<UNiagaraSystem, FNiagaraSystemViewModel>`.

### 2.2 Data-Only Execution Mode (`bIsForDataProcessingOnly`)
- Citing [`NiagaraSystemViewModel.cpp:178-182`](file:///C:/Program%20Files/Epic%20Games/UE_5.8/Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Private/ViewModels/NiagaraSystemViewModel.cpp#L178-L182):
  ```cpp
  if (bIsForDataProcessingOnly == false)
  {
      SetupPreviewComponentAndInstance();
      SetupSequencer();
  }
  ```
- Passing `FNiagaraSystemViewModelOptions.bIsForDataProcessingOnly = true`:
  - Completely suppresses Sequencer and Preview Component initialization, avoiding heavy rendering/audio dependencies in automation.
  - Still constructs `FNiagaraEmitterHandleViewModel` and `UNiagaraStackViewModel`, building the full stack entry hierarchy (`StackRoot->RefreshChildren()`).

---

## 3. Test Fixture & Verification Matrix

Implemented as an independent automation test:
- **Test Path:** `VFXForge.Niagara.ModuleInput.ChildLiteralViewModel`
- **Source:** [`Source/VFXForge/Private/Tests/VFXForgeNiagaraModuleInputWriteTests.cpp`](file:///D:/01_Work_Projects/ExampleProject/Plugins/VFXForge/Source/VFXForge/Private/Tests/VFXForgeNiagaraModuleInputWriteTests.cpp)

### 3.1 Exact Hierarchical Identity Verification
Rather than picking the first input matching `Minimum`, the test verifies:
1. `OwningFunctionCallNode.NodeGuid == DynamicInputNode->NodeGuid`.
2. Function identity matches `RandomRangeFloat`.
3. Parameter handle matches `Module.Minimum` and `Module.Maximum`.
4. Type definition matches `FNiagaraTypeDefinition::GetFloatDef()`.

### 3.2 Verification Flow & Multi-Stage Write
1. **Initial Baseline:**
   - Fixture initialized with `Minimum = 2.0f`, `Maximum = 3.0f`.
   - Asserts `MinInput->GetLocalValueStruct()` reads `2.0f` and `MaxInput` reads `3.0f`.
2. **Stage 1 (`compile: false`):**
   - Surgically writes `Minimum = 2.5f` with `compile: false`, `dry_run: false`, keeping Minimum below Maximum.
   - Records immediate readback from `MinInput->GetLocalValueStruct()`.
   - If immediate sync does not match, runs public `StackViewModel->Tick()` and verifies post-tick value (distinct deferred evidence).
   - Asserts sibling `MaxInput` remains untouched at `3.0f`.
3. **Stage 2 (`compile: true`):**
   - Surgically writes `Minimum = 1.0f` with `compile: true`, `dry_run: false`.
   - Records immediate readback from `MinInput->GetLocalValueStruct()`.
   - If immediate sync does not match, runs public `StackViewModel->Tick()` and verifies post-tick value.
   - Asserts sibling `MaxInput` remains untouched at `3.0f`.
4. **Clean Teardown:**
   - `SystemViewModel.Reset()` executed before fixture package destruction.

---

## 4. Current Status and Residual Risks

- **Runtime Status:** `VM_VALUE_SYNC_FIXTURE_VERIFIED` on UE 5.8.3 (2026-10-04); no live Slate repaint verification.
- **Source review corrections:** Fixed an out-of-scope immediate-sync summary variable, guarded buffer reads, matched exact dynamic GUID/script/function/type, and kept the test range valid. Runtime operation code unchanged.
- **Initial execution:** Build succeeded, but test runner crashed during ViewModel initialization before exporting an index (`Saved/Logs/ChildLiteralViewModel.log`, process exit 1). Native assertion `NiagaraMessageManager.cpp:291` requires a nonzero message asset key. Fixture now sets public `ViewModelOptions.MessageLogGuid = FGuid::NewGuid()`; `NiagaraSystemViewModel.cpp:120,912-914` forwards this key. Repair build and six-test execution succeeded as recorded below. Initial crash is not a test PASS.
- **Certification Scope:**
  - Parameter Store mutation and compilation: **PASS (5/5)** in `ChildLiteralDefault`.
  - ViewModel Value Sync (`VM_VALUE_SYNC`): **PASS** in data-only fixture. Immediate reads matched both writes, without public Tick fallback.
  - Slate Visual Sync (`SLATE_UI_PENDING`): Remains pending / non-guaranteed for headless tools.

## 5. Execution Evidence

- `Saved/Logs/ChildLiteralViewModelRepairBuild.log`: Development build **Succeeded**.
- `Saved/Automation/ChildLiteralViewModelRepair/index.json`: **6 succeeded / 0 failed**, zero test warnings/errors. Includes the new ViewModel test plus five previous writer/inspection regressions.
- `Saved/Logs/ChildLiteralViewModelRepair.log`: `[VM Verification Summary] compile=false immediate: true, compile=true immediate: true`.
- Same retained data-only SystemViewModel and exact child entries were read before/after writes. `GetLocalValueStruct()` returns its cached `InputValues.LocalStruct` directly (`NiagaraStackFunctionInput.cpp:2235`), rather than performing a new parameter-store lookup. Immediate cache synchronization is therefore observed; no private refresh, reload or public Tick was used on the passing path.
- Minimum values: baseline 2.0, no-compile write 2.5, compiled write 1.0. Maximum stayed 3.0.
- Initial crash log remains separate, with no fabricated initial automation index. The corrected fixture adds a unique message key through the public options struct; no engine or runtime-operation patch.
- Limits: data-only fixture is not an already-open interactive editor window; no rendered Slate repaint, gameplay simulation, performance or general leak-free lifetime claim. Destructor RAII is used, but no dedicated leak stress test was performed.
- Deferred Tick fallback was not executed in the passing run and is not certified. If it refreshes/finalizes stack entries, retained raw child pointers require revalidation or reacquisition before use; current evidence supports only the immediate path. No claim is made that Slate repaint requires user interaction or focus.
- Independent review `FORGE-CHILD-VM-REVIEW-01` (bound Flash 3.8 High / M318 reply) inspected source, initial crash, build and repair index and confirmed the fixture result. Its broad log-cleanliness statement is narrowed to zero warnings/errors recorded by these six automation tests; general UE startup messages are not certified clean. Branch closed without additional runtime refactoring.
- Exact migration project reopened and selected after tests: PID 27704, UE `5.8.3-58210709+++UE5+Release-5.8`, plugin 0.2.1, server instance `A60993104AD194DC044B6E86EB830E29`. Protected `L_VFX`, `NS_MagneticCore` and `NS_Explosion` asset hashes matched previous baselines. Runtime-operation SHA256 remains `73AC0470121AD8374C6328F47DC755173A72C336EB988FBE83767B9DACD76AAE`.
