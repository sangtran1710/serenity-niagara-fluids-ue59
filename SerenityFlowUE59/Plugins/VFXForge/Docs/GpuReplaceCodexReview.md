# GPU replacement review

Date: 2026-10-05. Scope: FORGE-NATIVE-GPU-REPLACE-01; independent source and execution review, not rendered visual approval.

## Established evidence

- Read the bound implementation handoff `08b44ec5ca27`, the replacement test and shared capture helper in `VFXForgeNiagaraNativeChainTests.cpp`, and the six saved runner records. All six records report successful automation with zero test errors/warnings.
- Independently reran `VFXForge.Niagara.NativeChainGpuReplaceSimulation` using UnrealEditor-Cmd PID 41908, without rebuilding or closing GUI PID 17340. Report: `Saved/Automation/ForgeGpuReplace_CodexReview_20261005_01/index.json`; log: matching name under `Saved/Logs`.
- Independent result: 1 succeeded, 0 failed/notRun/inProcess, 0 test errors/warnings, engine duration 4.965830 s, process exit code 0. Engine 5.8.3 CL 58210709, RTX 3070, D3D12 SM6.
- All four captures contain 38 particles. Per-particle color assertions support baseline `(0.5,0.75,1,1)`, replacement `(1,0.2,0.1,1)`, and restoration of baseline within 1e-4, with an independently assembled Color control.
- Mean Z and mean Vz comparisons pass the stated 2 cm / 5 cm/s bounds. This is not a full per-particle kinematic invariance proof.
- Five protected assets/retained fixtures independently hashed before and after the rerun; every hash matches the reported baseline.

Automation-level zero errors is not a clean whole process log: the concurrent headless process logged listener bind errors on ports 8000 and 19090, already occupied by other services/GUI. The GPU test passed, but this run does not verify a live bridge connection.

## Closure requested

1. Make required Color Mode/Lifetime Mode discovery and enum reflection checks fail closed instead of silently skipping absent metadata.
2. Compare captured emitter handle GUIDs after mutations; re-fetch current emitter data and GPU script to assert GPUComputeSim, strict compile status and readiness before each capture.
3. Assert captured Lifetime=5 and sorted Age distribution comparability if retaining those claims. Current shared capture checks only finiteness of these fields.
4. Calculate color error maxima if reporting measured deltas; the current summary prints expected color constants, not measured maxima.
5. Document `.gui_inuse` copies accurately: closing the GUI releases file handles, but does not automatically delete/restore renamed files. No binary swapping or GUI shutdown is requested.

Read-only closure challenge dispatched as `8abb338ca818`, Flash 3.8 High, to the existing Antigravity conversation. No native source or production assets changed during this review. Preserve prior reports and do not broaden closure into an engine-wide audit.

Challenge collected and reviewed on 2026-10-05. Codex accepted the bounded test-local closure, retaining mean Z/Vz scope and rejecting any automatic binary-cleanup or unmeasured timing claims. Implementation dispatched as `d4324e194235`, Flash 3.8 High, with no binary swapping or GUI shutdown, unique report exports and one completion callback. Implementation/build results remain pending; dispatch is not verification.

## Status

GPU replacement color response and bounded closure: accepted after the independent review below. Fresh-component simulation only; no active-world hot reload, sprite rasterization, visual quality or performance-budget approval.

## Closure adjudication

- Collected bound implementation `d4324e194235` (Flash 3.8 High) and inspected mandatory enum reflection/readbacks, fresh emitter/GPU readiness gates before all four captures, count gates, Lifetime checks, sorted Age comparisons and calculated color maxima in the current source.
- Independently inspected all six closure `index.json` reports and their runner records: each selector succeeds with zero automation errors/warnings. The current UBT log records 4/4 actions, executor 19.25 s and total 23.83 s. This reused build-log path now contains closure evidence, not an immutable record of the earlier build.
- Independently reran the current closure binary in UnrealEditor-Cmd PID 41720. Report: `Saved/Automation/ForgeGpuReplace_CodexReview_20261005_02/index.json`; matching log under `Saved/Logs`. Result: 1 succeeded, 0 failed/notRun/inProcess, zero automation errors/warnings, engine duration 4.921500 s, process exit 0.
- Four captures each contain 38 particles. Calculated expected-color errors, replacement/control differences and restoration/baseline differences print 0.000000 at six-decimal precision. Lifetime checks and sorted Age comparisons pass; sorted maximum Age deltas print 0.000000 s. Mean Z/Vz comparisons pass their stated bounds. This does not establish bitwise identity or full indexed XYZ identity.
- Independently recalculated all five protected hashes after the rerun: exact baseline matches. This proves unchanged bytes for those five files only, not an audit of every Content file or all in-memory dirty packages.
- Corrected documentation API names to `GetLastCompileStatus()` and `HasOutstandingCompilationRequests(true)`, build action count, and overly broad kinematic wording. Both ports 8000 and 19090 report listener bind errors in the whole process log; automation success is not live bridge verification.
- No production C++ change, production asset save, GUI shutdown or binary rename was performed in this review. Existing `.gui_inuse` files were left untouched. Previous independent report `_01` remains preserved.

Next bounded read-only challenge dispatched as `7784f017f36b`: public MoveModule GPU execution-order response, with no input re-authoring after baseline and no test-level forced compilation. Implementation is not authorized by dispatch alone; Codex will adjudicate the challenge first.

## GPU Move handoff

Challenge `7784f017f36b` collected and adjudicated. Public MoveModule destination logic and existing owning-script invalidation independently inspected; Alternative A accepted with an additional requirement to establish the current ScaleColor input source rather than treating the CPU test comment as native asset evidence.

Implementation `89f5dd026321` dispatched to Antigravity using Flash 3.8 High. Scope: one test-local `VFXForge.Niagara.NativeChainGpuMoveSimulation` and appended verification documentation. Standard GPU load-flush only, zero input re-authoring after baseline, stable node/emitter GUIDs, independent Order B control, readiness gates, measured color maxima and bounded mean kinematics. Seven focused test selectors requested if build available. No production repair, asset save, GUI restart or binary swapping authorized. Results remain pending; transport verification is not build/runtime verification.
