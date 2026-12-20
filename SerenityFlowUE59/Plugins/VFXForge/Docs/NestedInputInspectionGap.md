> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Inspection Gap: Nested Dynamic Inputs (UE 5.8)

## 1. Top Gaps (Inspection & Capabilities)

### 1.1 Child Rapid Iteration Values Are Ignored (Patched; fixture verified)
- **Root Cause (Code Level):** `DescribeInputSourceTree` previously checked if the parameter was driven by a stack override pin. If the override pin was absent (`ChildPin == nullptr`), it unconditionally fell back to the asset's default script value (`DescribeFunctionInputDefault`). This ignored the fact that artist local literal values on child pins are compiled directly into the `RapidIterationParameters` store under a generated alias, meaning real parameter values were masked by defaults.
- **Resolution:** A fallback branch was added to `DescribeInputSourceTree` that explicitly checks `RapidIterationParameters` for the presence of the exact alias before defaulting.

### 1.2 Surgical Child Literal Editing (Implemented; fixture verified)
- **Root Cause:** `SetModuleInput` explicitly checks if `INPUT_HAS_OVERRIDE` and fails early if a Dynamic Input node occupies the slot.
- **Existing capability:** `set_niagara_module_input_source` / `ApplyDynamicChildren` can construct nested input sources when replacing the parent source tree. This is not the same as editing one existing child while preserving parent identity and sibling branches.
- **Resolution:** `set_niagara_module_child_literal` edits one existing RI child at one dynamic-input nesting level, preserving siblings and parent identity. It does not promote defaults or replace overrides. Default `dry_run=true`; explicit false is required to write. Control flags must be JSON booleans.
- **Evidence:** Development build and six focused tests passed in `Saved/Automation/ChildLiteralViewModelRepair/index.json`, including immediate data-only ViewModel cache synchronization for compile=false/true. See [writer limits](NestedInputWriterPlan.md), [fixture coverage](ChildLiteralTestCoverage.md), and [ViewModel evidence](ChildLiteralViewModelVerification.md). Slate repaint and production runtime remain unverified.

### 1.3 Budget Source Cap Loophole (Patched; fixture verified)
- **Root Cause:** `DescribeInputSourceTree` checks `InOutNodeCount > Context.MaxSourceNodesPerInput` on entry, but the fallback sibling loop increments the count without checking the limit immediately. Finite sibling enumeration can therefore exceed the intended cap before another recursive check.
- **Resolution:** The child loop now stops before allocating another source when the budget is exhausted, and marks the containing source tree `truncated: true`, `reason: source_node_budget`. This covers RI, default and override children without changing their precedence. Check nested source-tree truncation, not just the top-level module/input caps.
- **Reproduction:** Before rebuild, a live read of `NS_Explosion/Explosion/EmitterUpdate/SpawnBurst_Instantaneous` requested budget 1 but returned source count 6 without a truncation flag.
- **Verification (2026-10-04):** Development build succeeded (`Saved/Logs/SourceBudgetBuild.log`). The three inspector regression tests passed, zero test warnings/errors (`Saved/Automation/SourceBudget/index.json`, `Saved/Logs/SourceBudgetValidation.log`). Nested fixture tests now exercise budgets 1 and 2 in all four default/RI/override/removal phases, assert exact source count, returned-child count, explicit truncation reason and a clean package. Live post-rebuild readback on the same target in UE 5.8.3 (PID 4404) returned count 1 for budget 1, count 2 for budget 2, both explicitly truncated; budget 64 returned all 6 sources with Minimum=2, Maximum=3, Seed=0 and no source truncation.

## 2. Testing & Verification

A dedicated headless testing fixture (`FVFXForgeNiagaraNestedInputsTest`) has been appended to `VFXForgeNiagaraInspectionTests.cpp` to validate the Child RI logic.

### 2.1 API Integration
- The test obtains versioned data using `Handle.GetInstance().GetEmitterData()` and calls `Data->GetScript(ENiagaraScriptUsage::EmitterUpdateScript, FGuid())`.
- Graph construction navigates via `Cast<UNiagaraScriptSource>(StageScript->GetSource(FGuid()))->NodeGraph`.
- Target Dynamic Input injection utilizes native UI stack API `FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin` with an empty variable GUID `FGuid()` constraint to acquire the parent override map pin.
- RI aliases use `FNiagaraParameterHandle::CreateAliasedModuleParameterHandle`, `DynamicInputNode->GetFunctionName()` and the emitter object's unique name. The test uses the exported `FNiagaraUtilities::ConvertVariableToRapidIterationConstantName` (`NiagaraCommon.h:1594`), matching the inspector; `CreateRapidIterationParameter` is not exported for an external plugin call.
- Test verification rigidly uses explicit target lists: `inputs` for Rapid Iteration overrides and literal assignments, and `default_inputs` for `script_default` fallback assertions.
- All JSON object dereferences strictly use `TestTrue` bounds checks and `TryGetObjectField`. 

### 2.2 Scenarios Covered
- **Zero & Non-zero RI Assignment:** Validates child attributes are read as `rapid_iteration`.
- **Default Fallback:** Validates that removing RI correctly reverts attribute reporting to `script_default` inside `default_inputs`.
- **Child Override Priority:** Mocks an explicit override parameter literal assigned to the child pin and validates it returns as `literal`, taking precedence over the RI store value.

## 3. Status

**BUILD_AND_FIXTURE_TESTS_PASS** (2026-10-04): After the user closed the editor, Codex built `ExampleProjectEditor Win64 Development` successfully using the actual isolated project. The initial detoured build stalled and was cancelled; `-NoUBA` completed compilation and linking after correcting three test compiler errors (versioned `GetSource` argument and two shared-pointer validity checks). No global build configuration was changed.

- Engine verified in automation log: UE 5.8.3, CL 58210709.
- `VFXForge.Niagara.NestedModuleInputsRead`: 1/1 Success, zero test warnings/errors. Report: `Saved/Automation/NestedModuleInputs/index.json`; log: `Saved/Logs/NestedModuleInputsValidation.log`.
- Regression: `VFXForge.Niagara.InspectorRead` and `VFXForge.Niagara.ModuleInputsRead`: 2/2 Success, zero test warnings/errors. Report: `Saved/Automation/NestedInputRegression/index.json`; log: `Saved/Logs/NestedInputRegression.log`.
- Tests ran unattended with NullRHI against temporary fixtures. The command-line editor exited normally. No production asset was intentionally modified or saved, and no interactive editor was forced closed.
- Live bridge readback also passed on 2026-10-04 after Codex launched and selected the isolated project's UE 5.8.3 editor (PID 2660). `get_niagara_module_inputs` on `NS_Explosion`, emitter `Explosion`, stage `EmitterUpdate`, module `SpawnBurst_Instantaneous` returned `RandomRangeInt` child RI values Minimum=2, Maximum=3 and Random Seed=0. Module/input truncation flags were false. The request was read-only; this verifies stored authored values, not actual runtime burst counts.
- These results establish authored-value readback for the fixture scenarios and this live asset, not rendered FX quality, GPU simulation correctness, or performance readiness. `compile_outstanding` remained true and stack visibility remained unknown where no matching live stack entry existed. Regression-negative execution against the original inspector remains unverified.

### Final source review
- Codex corrected three remaining test defects: emitter-object access, module JSON key (`function_name`), and the unexported RI helper call. Added the exact stage filter and package-clean assertions for override/removal reads.
- Final review backup: `Saved/ForgeToolingBackups/FORGE-NESTED-04-REVIEW/`.
- Source review was followed by the build and fixture runs above. The first plugin rebuild occurred after the user closed the editor. Later builds used clean-state checks and graceful closure under the user's lifecycle authorization. Surgical writing is now implemented within the strict v1 boundary above; full source-tree replacement remains available for unsupported child source modes.
