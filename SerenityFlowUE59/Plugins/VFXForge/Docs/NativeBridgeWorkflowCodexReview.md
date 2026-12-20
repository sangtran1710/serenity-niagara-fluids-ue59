> Distribution note: project identifiers in this record are anonymized examples. Original records are retained outside the distributable plugin. Historical verification is not certification for this engine port.

# Native JSON workflow review

Date: 2026-10-05. Target: ExampleProject. Scope: one canonical Niagara authoring workflow through the in-process JSON-RPC dispatcher; actual HTTP transport remains pending.

## Challenge adjudication

Collected challenge `fdf079f466c3` and independently inspected the server's private dispatcher/friend declaration, existing SessionIsolation test, Niagara compile tool registration and structuredContent/isError response assembly.

Accepted Alternative A with corrections:

- Being in the same file or inheriting a friend class does not confer C++ friendship. Authorize one `WITH_DEV_AUTOMATION_TESTS`-guarded friend for a separate `FVFXForgeMcpNiagaraWorkflowTest`; do not expose a public testing API or modify the existing SessionIsolation case.
- Register the real Niagara toolset, preserving delegate-owner lifetime. Use actual toolset/tool names and schemas rather than plan shorthand.
- Serialize genuine JSON-RPC messages through the dispatcher and validate envelope IDs, structuredContent, isError and refusal behavior. This does not verify HTTP scheduling, origin checks, external gateway selection or network transport.
- Use one disposable uniquely named in-memory /Game test fixture and verify the runner project identity before its creation. No disk saves, recursive directory deletion or global CollectGarbage. AssetDeleted is appropriate only for fixture assets previously announced through AssetCreated.
- Compile tool source calls RequestCompile and WaitForCompilationComplete(false,false); its schema does not promise completed GPU shaders. Keep this a CPU authoring/readback test and report any native load-flush setup helper separately.

## Dispatch

Implementation `7026eec84a03` sent to Antigravity using Flash 3.8 High. Requested selector: `VFXForge.MCP.NiagaraWorkflow`, plus SessionIsolation and CPU Move regression. Scope is the new test, one guarded friend declaration and documentation only. Preserve ReviewLab, protected assets, existing test behavior, current GUI and binary files. No ports changes, integration installation, binary swaps or forced compile hacks authorized. Unique evidence and five protected hash comparisons required.

Status: implementation/build/test pending; verified delivery is not a verified capability. Completion callback requested for independent review.

## Implementation review — 2026-10-06

Collected bound result `7026eec84a03`, inspected the full new test/header, three original index reports and runner record. All three reports show Success with zero automation errors/warnings. Stored build log `_02` records executor 12.10 s and total 13.25 s; callback total 13.57 s does not match the stored log. Runner tags use 20261005 but execution began 2026-10-06 local time; retain original paths.

Independently reran `VFXForge.MCP.NiagaraWorkflow` with UnrealEditor-Cmd PID 12604, exit 0. Report: `Saved/Automation/ForgeMcpWorkflow_CodexReview_20261006_01/index.json`; matching log under `Saved/Logs`. Result: 1 succeeded, zero failed/notRun/inProcess, engine duration 2.778978 s. No error/bind-error matches found in this rerun log. Five protected hashes recalculated after the rerun match baseline. No GUI process was found before launching the scoped test process.

### Findings requiring bounded closure

- Discovery validates toolset success/name only, not actual tool list or required schema; request/response ID and jsonrpc version correlation is absent.
- Several response assertions are followed by unguarded pointer dereferences. Native fixture creation/setup operation return values are also ignored before dependent work. Require early failure gates and scoped owned-memory cleanup, not broader production repairs.
- Input readback scans all returned emitter/stage/module entries with loose Color matching, without identity/write_type/source/uniqueness checks. Readback occurs only before Move; repeat after Move and compile to verify retained authored value.
- Missing-session tools/list before fixture creation proves handshake refusal, not refusal of a mutating request against a fixture. One representative mutation refusal with unchanged baseline is sufficient.
- Native setup and graph checks remain native boundaries; they are not JSON transport evidence. No actual HTTP, origin security, gateway selection, particle simulation or visual/performance claim is accepted.

Challenge `84647397937a` dispatched using Flash 3.8 High for a small test-local closure: one response/call helper, real discovery/schema assertions, scoped readback before/after Move, and RAII cleanup. Do not expand into HTTP work yet. Current happy-path dispatcher execution is reproduced; complete workflow-contract verification remains pending closure.

## Closure adjudication — 2026-10-06

Collected challenge `84647397937a`. Accepted Alternative A after independently checking registry/inspection source: describe_toolset uses `input_schema`, required fields vary by tool, and inspection objects expose actual canonical identity fields rather than the plan's shorthand. Require schema-driven request/readback targeting and safe correlated response gates. Preserve the established D3D12 runner rather than introducing NullRHI for CPU Move readiness.

Implementation `fe6d1011b1a3` dispatched to Antigravity using Flash 3.8 High. Scope: the new workflow test and its documentation only. Add scoped owned-memory cleanup and fail-closed fixture setup, one mutation-session refusal with invariant snapshot, exact authored-color readback before/after Move and compile, discovery/schema and envelope assertions. Three focused selectors and five protected hashes requested; unique new dated evidence. No HTTP expansion, GUI restart, binary swapping, production repair or asset saving authorized. Results pending; completion callback requested.

## Closure source review and independent rerun

Date: 2026-10-06. The completion callback was checked against source and stored build/report files. Collecting `fe6d1011b1a3` returned `conversation_interleaved`; no bound-reply collection success is claimed. Stored build confirms 14.17 s executor / 15.25 s total. Scoped rerun PID 3992 completed with engine exit code 0; report `Saved/Automation/ForgeMcpWorkflow_CodexReview_20261006_02/index.json` records Success. Five protected file hashes recalculated match baseline; this establishes their disk bytes only, not all Content or RAM dirty state.

Retained authored color is now read back after Move and compile without reauthoring. Remaining bounded source findings:

- RAII tracking starts only after both creations and loads succeed. A failed emitter creation can leave the previously created system untracked.
- Missing-session mutation refusal checks stack/GUID invariance but not the color value it attempted to change.
- Schema assertions cover selected properties/required entries, not exact sets. In particular compile's required asset_path is not asserted.
- Cleanup documentation overclaims elimination of all leaks/dirty RAM. MarkAsGarbage schedules collection; neither cleanup execution nor file hashes prove that universal claim.

Read-only challenge `a30848b81b58` dispatched using Flash 3.8 High for one small test/document correction. No production mutation or HTTP expansion authorized. Happy-path dispatcher behavior is reproduced; full stated closure remains pending the above corrections.

## Final bounded acceptance — 2026-10-06

Collected bound implementation `2f655a1e6622` with verified Flash 3.8 High selection. Source now tracks System before emitter creation, establishes a valid-session baseline color and checks fresh retained color/source/write_type after missing-session refusal, and retains target color across Move/compile without reauthoring. Accepted selected schema contract assertions. Independent NSchema inspection confirms asset_path is omitted from required to support system_path; the earlier request to assert it required was incorrect.

Current-source independent rerun: PID 5856, exit 0, report `Saved/Automation/ForgeMcpWorkflow_CodexReview_20261006_03/index.json`, 1 succeeded, zero failed/warnings/notRun/inProcess, engine duration 2.480030 s. Five protected hashes match baseline. No Error/bind-error log matches found. Stored Anti regression records show SessionIsolation and CPU Move success; those records precede the final test-source timestamp and are not described as a current-binary rerun. Current stored build log records executor 14.08 s / total 15.18 s, not the callback's 13.42 / 15.49 s; its path was reused, so provenance of the earlier timing is not established.

Accepted scope: canonical in-process JSON dispatcher authoring/refusal/readback workflow. Cleanup is scheduled UObject collection, not a universal leak-free guarantee. Hashes establish five disk files only, never RAM dirty flags. No actual HTTP transport, live GUI refresh, render quality or performance claim. Close this bounded test branch and evaluate an external HTTP workflow separately.
