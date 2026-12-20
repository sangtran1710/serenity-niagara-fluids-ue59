# Test Coverage Report: Surgical Nested Child Literal Writer

## 1. Overview & Execution Status
- **Target Suite:** `VFXForge.Niagara.ModuleInput.SetChildLiteral` & `VFXForge.Niagara.ModuleInputSourceTree`
- **Source File:** `Source/VFXForge/Private/Tests/VFXForgeNiagaraModuleInputWriteTests.cpp`
- **Execution State:** `FIXTURE_VERIFIED` on UE 5.8.3 (2026-10-04). Development build succeeded; five focused headless automation tests passed, zero test warnings/errors. No Git commit or rendered/UI synchronization verification is claimed.

---

## 2. Test Matrix: `FVFXForgeNiagaraChildLiteralWriteTest`

| Test Section | Scenario | Preconditions / Setup | Expected Outcome | Verification Method |
| :--- | :--- | :--- | :--- | :--- |
| **1. Identity Rejection** | Wrong dynamic function or script path | Dynamic input attached to `Module.SpawnRate` | Rejected upfront with `DYNAMIC_IDENTITY_MISMATCH` | `ResultErrorCode == DYNAMIC_IDENTITY_MISMATCH` |
| **2. Default Rejection** | Child input sitting on `script_default` | Primary RI entry removed from store | Rejected with `RAPID_ITERATION_NOT_FOUND` | No promotion from default in v1 |
| **3. Type Mismatch & NaN** | Invalid type or NaN numeric value | Passing `bool` to float or `NaN` double | Rejected with `INPUT_TYPE_MISMATCH` / `INVALID_ARGUMENT` | Parameter store remains uncorrupted |
| **4. Success Path** | Surgical edit of float (`2.0` $\to$ `1.0`) | `RandomRangeFloat` with Min=2.0, Max=3.0 | Min becomes 1.0, Max remains 3.0, Node GUID preserved | Parameter store memory + compile verification |
| **4a. Reader Roundtrip** | Inspection roundtrip via `ReadInput` | System compiled after edit | `source_tree.inputs` reports `Minimum == 1.0` | `ReadInput` (`get_niagara_module_inputs`) |
| **4b. Mirror Equality** | Surviving mirror byte agreement | System spawn/update scripts present | Any surviving mirror key equals 1.0f | Pruned keys tolerated; surviving keys asserted |
| **4c. Zero Value** | Setting literal to `0.0` | Float input `Minimum` | Successfully sets 0.0f, not rejected as falsey | Store reads back `0.0f` |
| **5. Override Rejection** | Child has local MapSet override pin | Pin attached via `GetOrCreate...OverridePin` | Rejected with `CHILD_HAS_OVERRIDE` | Pin removed via `RemovePin` (MapSet chain preserved) |
| **6a. Clean Rollback** | Failure injection on clean package | `bInjectFailurePostStoreMutation = true`, Clean package | Value restored to 1.0, package remains clean | `Package->IsDirty() == false` |
| **6b. Dirty Rollback** | Failure injection on dirty package | `Package->SetDirtyFlag(true)` | Value restored, package remains dirty | `Package->IsDirty() == true` |
| **6c. Absent Key Rollback** | Absent mirror key with `compile=false` | Mirror store lacking key, failure injected | Introduced key removed from mirror, primary restored | `GetParameterData == nullptr` on mirror |
| **7. Dry-Run Mode** | Validation without write | `dry_run = true` | `success = true`, `compile_status = not_requested` | Store bytes unchanged |
| **7a. Omitted Dry-Run** | Safe default when field is absent | Remove `dry_run` from valid request | Defaults to true, no compile/write | Minimum, Maximum, node GUID, clean package and outstanding compile state preserved |
| **8. Fractional Integer** | Passing `1.5` to integer input | `RandomRangeInt` attached to `Module.SpawnGroup` | Rejected with `INVALID_ARGUMENT`, store untouched at 2 | `RI_IntMin` retains original `2` |
| **9a. Save Without Compile** | `save_asset: true` with `compile: false` | Valid parameters | Rejected upfront with `INVALID_ARGUMENT` | Store bytes untouched at 1.0 |
| **9b. Malformed Flags** | Non-boolean string passed to bool field | `dry_run = "not_a_bool"` | Rejected upfront with `INVALID_ARGUMENT` | Validation rejects before touching store |

---

## 3. Diagnostic Instrumentation: `FVFXForgeModuleInputSourceTreeTest`
Initial diagnostic run retained the failing `RangeChildren->Num() == 2` assertion:
- **Diagnostic Logging:** Added `AddInfo` dump logging total children count, each child's `input_name`, and its source `kind`.
- **Observed:** UE 5.8 V2 RandomRangeFloat returned three children: `Module.Minimum` (literal), `Module.Maximum` (literal), `Module.Random Seed` (rapid_iteration).
- **Evidence-backed correction:** The final test requires exactly three unique expected names, their source kinds and values (2, 7, 0). It rejects unknown/missing/duplicate children rather than merely relaxing the count. The initial failing report is preserved separately.

---

## 4. Safety Guardrails & Seam Isolation
1. **RAII Seam Cleanup:** Test section 6 introduces `FScopedFailureReset` to ensure `FVFXForgeNiagaraInputSourceOperations::bInjectFailurePostStoreMutation` is guaranteed reset to `false` even if an assertion triggers early return.
2. **Graph Preservation:** Cleaned up test override pins strictly via `OwningNode->RemovePin(&Pin)` rather than deleting MapSet nodes, preventing severance of the parameter-map execution chain.
3. **Operation repair after execution:** The first run exposed a real control-validation defect in `SetModuleChildLiteral`: UE `TJsonValueString::TryGetBool` coerces arbitrary strings and returns true. A malformed `dry_run` string changed fixture data. The operation now requires `EJson::Boolean` for `save_asset`, `dry_run` and `compile` before resolving/editing the asset. String `"false"`, numeric zero and null are rejected for all three flags, with unchanged-store assertions. No tool registration or production asset changes.

## 5. Independent Build and Execution Evidence

- Initial run: `Saved/Automation/ChildLiteralCoverage/index.json`, **3 passed / 2 failed**. Child writer failed malformed-flag rejection and unchanged-data checks; source-tree failed its two-child assumption. Not represented as PASS.
- Repair build: `Saved/Logs/ChildLiteralCoverageRepairBuild.log`, **Succeeded**.
- Final run: `Saved/Automation/ChildLiteralCoverageRepair/index.json`, **5 passed / 0 failed**, zero test warnings/errors. Log: `Saved/Logs/ChildLiteralCoverageRepair.log`.
- Passing tests: `ModuleInput.SetChildLiteral`, `InspectorRead`, `ModuleInputSourceTree`, `ModuleInputsRead`, `NestedModuleInputsRead` (all under `VFXForge.Niagara`).
- Review corrections also fixed the integer parent identifier to `Module.SpawnGroup`, checked successful value restoration, asserted dirty-package rollback byte integrity, and confirmed reader source kind.
- Backups: `Saved/ForgeToolingBackups/FORGE-CHILD-TESTS-01` and `FORGE-CHILD-VALIDATION-01`.
- Limits: tests run in memory with NullRHI, not rendered production FX; interactive Stack refresh, post-compile injected failure, and disk-save failure recovery remain unverified. Omitted `dry_run` regression added in follow-up; execution status recorded below.
- Editor reopened after validation: PID 35856, UE `5.8.3-58210709+++UE5+Release-5.8`, plugin 0.2.1, server instance `D767FB3145B98B53FB8E59BC803ECDFA`. Exact project directory and `set_niagara_module_child_literal` registration/schema were read back through the live bridge. This is registration evidence, not a live production write test.
- SHA256 checks before/after matched for `L_VFX.umap`, `NS_MagneticCore.uasset` and `NiagaraExamples/FX_Explosions/NS_Explosion.uasset`.

## 6. Follow-up Review and Safe Default

- Independent review `FORGE-CHILD-VALIDATION-REVIEW-01` read the source diff and both execution reports, confirmed the fix/test coverage, and identified missing omission-default regression. Bound reply used `MODEL_PLACEHOLDER_M318` (Flash 3.8 High).
- Review correction: `TJsonValueString::TryGetBool` reports conversion success, but arbitrary nonempty strings do **not** necessarily become true. The original malformed request bypassed validation and changed fixture data; the strict type repair prevents coercion regardless of resulting boolean.
- `FORGE-CHILD-DEFAULT-01`: test-only follow-up, backup under `Saved/ForgeToolingBackups/FORGE-CHILD-DEFAULT-01`. Development build succeeded (`Saved/Logs/ChildLiteralDefaultBuild.log`); all five focused tests passed with zero test warnings/errors (`Saved/Automation/ChildLiteralDefault/index.json`, log `Saved/Logs/ChildLiteralDefault.log`). Omission-default test confirms success, dry_run=true, compile_status=not_requested, unchanged Minimum/Maximum, dynamic GUID, clean package and outstanding compilation state. No runtime operation or schema changes needed (live schema already declares default true).
- After this follow-up the exact project was reopened and selected: PID 37772, UE 5.8.3, server instance `FED26FB54FFBA07A723203A9A46EDD79`. Three protected asset hashes still matched. Final test source SHA256 `A43B7E1781778FFA0EEE99A0EE701BBE40D5C4402C906187E6AB07E829994F72`; operation SHA256 `73AC0470121AD8374C6328F47DC755173A72C336EB988FBE83767B9DACD76AAE`.
