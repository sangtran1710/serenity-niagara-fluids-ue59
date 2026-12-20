# Design Note: Surgical Nested Child Literal Writer (UE 5.8)

## Implementation status (2026-10-04)

`set_niagara_module_child_literal` is implemented and linked in UE 5.8.3 (CL 58210709). Default `dry_run=true`; mutation requires explicit `dry_run=false`. `compile` defaults true; `save_asset` is required and saving without compilation is rejected.

- Development build: `Saved/Logs/ChildLiteralBuild.log` in the project root.
- Focused automation: 4/4 Success, zero test warnings/errors, `Saved/Automation/ChildLiteral/index.json` and `Saved/Logs/ChildLiteralValidation.log`. Covers child float mutation/identity/default/override/type/NaN rejection, sibling/GUID preservation, clean and dirty rollback, dry-run, and three inspector regressions.
- Native propagation follows `NiagaraStackGraphUtilities.cpp:3464`; the helper is not exported. One key is derived from the owning stage usage (`NiagaraStackFunctionInput.cpp:2763`) and propagated to the active native affected set. Source-store presence is mandatory; missing mirrored entries may be added, matching the native pattern. Compilation may prune unused mirrored entries. Surviving entries must agree and the source entry must retain the requested value.
- v1 rejects external script packages, bool/enum/static inputs, overrides and unverified/nonlocal defaults. Default verification is conservative, requiring metadata plus unlinked Map Get GUID-paired defaults. Unsupported representations are rejected, not guessed.
- Rollback restores store snapshots, cancels its own transaction and restores package dirty flags. If compilation was requested it recompiles restored state; `rollback_succeeded` is based on readback and compilation checks, not a hardcoded success. Post-compile/save failure injection and actual VM execution remain untested.
- Follow-up execution exposed malformed control-flag coercion; the writer now requires strict JSON booleans. The source-tree diagnostic established three children (Minimum, Maximum, Random Seed); its corrected test checks exact names, kinds and values, not a relaxed count. Initial failing evidence remains in `Saved/Automation/ChildLiteralCoverage/index.json`.
- Latest verification: Development build succeeded and **6/6** focused tests passed, zero test warnings/errors (`Saved/Automation/ChildLiteralViewModelRepair/index.json`). Coverage includes omitted `dry_run` safe default and immediate cached data-only ViewModel readback for both compile modes. See [fixture coverage](ChildLiteralTestCoverage.md) and [ViewModel evidence](ChildLiteralViewModelVerification.md).
- No production effect or rendered result was changed. SHA256 remained unchanged for `L_VFX.umap`, `NS_MagneticCore.uasset` and `NS_Explosion.uasset`. UI synchronization, runtime behavior and disk-save failure recovery are not certified.

The sections below record design intent; the implementation limits above and measured evidence take precedence over proposed tests.

## 1. Scope & Core Objectives
This design specifies a surgical writer for child input literals nested within Dynamic Input function call nodes (e.g. `Module.Minimum` on `RandomRangeInt`).

- **Baseline Acknowledgment:** Full tree replacement via `ApplyDynamicChildren` in `VFXForgeNiagaraInputSourceOperations.cpp` already supports writing complete nested trees without demonstrated parameter leaks. However, tree replacement requires resupplying the entire dynamic input subtree.
- **Surgical Goal:** Modify an existing local literal on a child input while strictly preserving sibling inputs (e.g., changing `Minimum` while keeping `Maximum` intact).
- **Scope Restriction (v1):**
  - **Existing RI Literals Only:** v1 requires child readback `source.kind == rapid_iteration` and independent confirmation that the exact typed variable exists in the native RI store. Child readback does not expose a `rapid_iteration_present` field.
  - **No Default Promotion:** Promotion from `script_default` is deferred pending candidate and lifecycle tests.
  - **No Graph Structure Mutation:** Rejects linked parameters, custom expressions, static switch inputs, object/data interfaces, and Custom HLSL traversal.
  - **No Graph Override Replacement:** Does not replace or remove local override pins (MapSet nodes).

## 2. Preconditions and Identity Verification
To prevent ambiguous mutation or corrupting unintended graph nodes, the caller must supply an exact hierarchical path and function identity:

1. **Exact Path Hierarchy:** `EmitterName` $\to$ `Stage` $\to$ `ModuleName` $\to$ `ParentInputName` $\to$ `ChildInputName`.
2. **Function Identity Validation:** The intermediate `UNiagaraNodeFunctionCall` must match the expected exact script object path and function-call identity, not merely a display name such as `RandomRangeInt`. Ambiguity is rejected. v1 supports one dynamic-input nesting level; deeper traversal remains out of scope.
3. **RI Candidate Verification:** Citing native `NiagaraStackFunctionInput.cpp:2276` (`UNiagaraStackFunctionInput::IsRapidIterationCandidate`):
   ```cpp
   return !IsStaticParameter() 
       && FNiagaraStackGraphUtilities::IsRapidIterationType(InputType) 
       && DefaultInputValues.Mode == EValueMode::Local;
   ```
   The child parameter must qualify as a non-static, supported rapid iteration type whose default value mode is local (not bound to external attributes or graphs).

## 3. Native API & Parameter Store Mutation

### 3.1 Exported Name Conversion
`FNiagaraStackGraphUtilities::CreateRapidIterationParameter` (in `NiagaraStackGraphUtilities.h:306`) is **not** exported (`NIAGARAEDITOR_API` missing).
Instead, the writer must use the exported engine utility in `NiagaraCommon.h:1594`:
```cpp
// Exported via NIAGARA_API in NiagaraCommon.h:1594
FNiagaraVariable NIAGARA_API FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
    FNiagaraVariable InVar, 
    const TCHAR* InEmitterName, 
    ENiagaraScriptUsage InUsage
);
```
The parameter handle is resolved using `FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(ChildInputName, DynamicInputFunctionName)`.

### 3.2 Script Propagation Pattern
Citing native `NiagaraStackFunctionInput.cpp:2505` (`UNiagaraStackFunctionInput::UpdateRapidIterationParametersForAffectedScripts`):
```cpp
for (TWeakObjectPtr<UNiagaraScript> Script : AffectedScripts)
{
    Script->Modify();
}

for (TWeakObjectPtr<UNiagaraScript> Script : AffectedScripts)
{
    bool bAddParameterIfMissing = true;
    Script->RapidIterationParameters.SetParameterData(Data, RapidIterationParameter, bAddParameterIfMissing);
}
```
In headless execution:
1. Resolve the exact native `AffectedScripts` membership before implementation. Do not assume the stage script is sufficient or write indiscriminately to every script. This is an implementation gate.
2. Call `Script->Modify()` on each script before mutating the parameter buffer.
3. Set raw parameter data in `Script->RapidIterationParameters`.

The native method subsequently calls `GetSystemViewModel()->ResetSystem()`. Equivalent lifecycle behavior for the tooling path must be verified separately; parameter-store mutation alone does not establish it.

## 4. Rollback and State Management
Direct parameter store writes do not inherently bypass compilation risks or guarantee editor UI synchronization.

- **Snapshot Rollback:** Before mutation, snapshot variable presence and exact bytes in every affected store. On failure restore all stores, including removing only entries introduced by this operation, then verify readback.
- **Package Dirty Tracking:** Record every affected package's original dirty flag. Rollback must preserve both initially clean and initially dirty states.
- **ViewModel / UI distinction:** Immediate cached `LocalValueStruct` synchronization passed on a retained data-only fixture for both compile modes, without manual refresh or reload. This does not establish Slate widget repaint in an open editor tab. `RefreshChildrenInternal()` and `OnMessageManagerRefresh()` are protected/non-public; no private refresh is used. Slate remains `UI_SYNC_PENDING`.

## 5. Verification & Test Plan
Testing must separate transient fixture readback from compiled asset execution:

- **Test 1: Surgical Mutation of Existing RI (Fixture Readback)**
  - Load fixture with nested `RandomRangeInt` (`Minimum = 2`, `Maximum = 3`).
  - Mutate `Minimum` to `1` via surgical writer, keeping a valid range.
  - Assert `Minimum` reads back `1` under `inputs` (`source.kind: rapid_iteration`).
  - Assert sibling `Maximum` remains strictly intact (`value: 3`).
- **Test 2: Rejection of script_default (Non-promoted)**
  - Attempt to surgically write to a child input that has no existing RI entry.
  - Assert operation returns `INPUT_NOT_RAPID_ITERATION` without allocating orphaned variables.
- **Test 3: Rejection of Overridden / Bound Inputs**
  - Attempt to write to a child input driven by a local override pin (MapSet) or linked parameter.
  - Assert rejection with clear error code.
- **Test 4: Type Mismatch Rejection**
  - Pass invalid type payload (e.g., float value to integer input).
  - Assert rejection and zero corruption of existing parameter buffer.
- **Test 5: Transaction Rollback on Failure**
  - Inject simulated failure after `SetParameterData`.
  - Assert previous byte buffer is fully restored and package dirty state preserved.
- **Testing Limitation Notice:** All headless tests validate fixture parameter store integrity only; live Editor stack UI synchronization remains marked as `UI_SYNC_PENDING`.
