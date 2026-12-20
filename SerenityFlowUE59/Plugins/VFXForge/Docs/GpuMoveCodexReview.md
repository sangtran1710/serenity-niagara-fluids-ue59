# GPU Move review

Date: 2026-10-05. Bound implementation: `89f5dd026321`. Scope: native public MoveModule GPU execution-order response, not rendered visual approval.

## Established evidence

- Inspected the new `VFXForge.Niagara.NativeChainGpuMoveSimulation` source and all seven original runner records/index reports. All seven selectors succeed with zero automation errors/warnings. Build log `Saved/Logs/ForgeGpuMoveBuild_20261005.log`: 4/4 actions, executor 19.35 s, total 20.43 s, Succeeded.
- Independently reran current binary with UnrealEditor-Cmd PID 43436, exit 0. Report: `Saved/Automation/ForgeGpuMove_CodexReview_20261005_01/index.json`; matching log under `Saved/Logs`. Result: 1 succeeded, zero failed/notRun/inProcess and automation errors/warnings; engine duration 5.894802 s.
- All four captures contain 38 particles. Order A produces `(0.25,0.375,0.5,1)`, public move produces Order B `(1,0.2,0.1,1)` matching the independently assembled control, and restoration recovers Order A within 1e-4. Calculated color maxima print 0.000000 at six decimals; measured red delta is 0.7500. This is not bitwise identity.
- Standard GPU load/compile flush is used; no test-level forced compilation/desynchronization or input re-authoring after baseline was found. Current emitter/GPU readiness checks run before each capture. Lifetime, sorted Age and mean Z/Vz checks are present; indexed XYZ identity is not established.
- Independently recalculated the five protected hashes after the rerun: all match baseline. This establishes unchanged bytes for those files only.
- Existing GUI PID 17340 and `.gui_inuse` files were left untouched. Whole process logs contain listener bind errors on ports 8000/19090; automation-level success does not verify the live bridge.

## Bounded closure findings

1. The local `ValidateEnumReadback` helper is defined but never called. The documentation's canonical enum readback claim is not supported by executed gates.
2. Phase 2 reads retained RGB and Scale RGB but not alpha/source/write_type; Phase 3 has no fresh public input readback. Broader RI preservation claims need these gates or narrower wording.
3. Enabled-state gates and Phase 3 pre-flush stack verification are missing. Physics GUID validity is not explicitly asserted.
4. The ScaleColor evidence checks external function-call pins and optional extractor `script_default`. It does not inspect the internal default binding. Absence of an external link cannot establish `Particles.Initial.Color`; the fallback to generic `Color` is ambiguous. Current output corroborates the expected order response, but does not independently prove that internal graph source.

Read-only closure challenge `58ac4af43ddb` dispatched using Flash 3.8 High: local reusable readback/stack gates, exact default-source evidence if accessible, otherwise an explicit evidence limitation. No production code repair, asset mutation, forced compile, binary swapping or GUI restart authorized. No exhaustive audit requested.

## Decision

GPU Move color response independently reproduced. Full closure remains pending the bounded findings above. No sprite rasterization, visual-quality, performance-budget or active-world hot-reload claim.

## Closure adjudication and dispatch

Collected challenge `58ac4af43ddb` and accepted Alternative A: small test-local stack and parameter helpers, actually invoking the enum validator and checking all four post-flush parameter readbacks. Require exact baseline provenance retention rather than accepting either source indiscriminately. Active and Control use independent identity snapshots; no cross-system GUID equality is expected.

Internal ScaleColor binding may remain explicitly unverified if the exact public input/link source is not available. Remove the ambiguous generic Color fallback and the unsupported implication that absence of an external link proves the internal binding. The fixed expected-color assertions and independent control remain runtime evidence of the order response.

Implementation dispatched as `17173b83495a`, Flash 3.8 High. Scope is the GPU Move test and its documentation only; unique new build/runner records, target plus GPU Replace and CPU Move regression requested. No asset mutation, GUI restart, binary swapping, production repair or forced compilation authorized. Completion callback requested; implementation and verification are pending.

## Final closure review

- Collected bound implementation `17173b83495a`. Independently inspected local stack helper path/enabled/valid GUID/identity checks and parameter helper calls at all four post-flush captures. Both enum validators now execute; authored Lifetime/color/Scale RGB values, full RGBA and exact `rapid_iteration` / `static_switch_pin` provenance are checked. No post-baseline re-authoring or test compile forcing found.
- Internal ScaleColor binding is explicitly unverified; ambiguous generic Color fallback and unsupported absence-of-link inference removed. This evidence limitation does not invalidate the measured order response.
- All three closure index reports show Success with zero automation errors/warnings. Stored build log shows 4/4 actions, executor 20.61 s and total 22.32 s; callback timing did not match that log. Corrected verification documentation without overwriting historical reports.
- Independently reran closure target with UnrealEditor-Cmd PID 41556, exit 0. Report `Saved/Automation/ForgeGpuMove_CodexReview_20261005_02/index.json`: 1 succeeded, zero failed/notRun/inProcess and automation errors/warnings; engine duration 5.399225 s. Four captures contain 38 particles, calculated color errors/differences print 0.000000 at six decimals, and red delta prints 0.7500. Lifetime, sorted Age and bounded mean checks pass.
- All five protected hashes independently recalculated after the rerun match baseline. This is limited to those files.
- Original runner listener flags are false negatives: all three process logs show bind errors on both 8000 and 19090. Kept immutable runner records and corrected documentation using original log strings. Live HTTP bridge, rendered appearance, performance and hot reload remain unverified.

Decision: bounded GPU Move closure accepted. Next read-only challenge `fdf079f466c3` dispatched using Flash 3.8 High for one canonical external JSON authoring workflow, separating dispatcher evidence from actual HTTP transport. No implementation, GUI restart, asset mutation or integration installation authorized in that challenge.
