# Niagara numeric input preservation guard

This is the first bounded preservation adapter, not a full-system lock or an art certificate. Available in isolated UE 5.8.3 and 5.3.2 candidates only. No production installation is implied.

## Agent workflow

1. Describe the Niagara toolset through the existing MCP gateway and confirm the intended project/session.
2. Inspect module inputs. Select one existing numeric rapid-iteration literal, using the exact system object path, emitter, stage, module and input identity.
3. Call `Niagara.capture_niagara_input_guard` through `call_tool`, with exactly six string fields: `asset_path`, `emitter_name`, `stage`, `module_name`, `input_name`, `input_type`.
4. Call the existing `set_niagara_module_input` with the same identity, the requested value, `lock_unmodified_inputs:true`, the returned `input_guard_token`, and `save_asset:false`. Normal authoring/knowledge approval still applies.
5. Read the write receipt and re-inspect the intended value. `unmodified_input_guard_verified:true` certifies only the profile below. Do not convert this into whole-system or visual acceptance.
6. A token is process-local, single-use, valid for five minutes; at most 16 retained tokens. A refused consumed token must be recaptured, not reused. Shutdown discards tokens.

Capture refuses outstanding compilation requests with `GUARD_SYSTEM_NOT_STABLE`; finish the host's current compile before recapturing. It does not compile on behalf of a read-only request.

## Locked profile

Profile identifier: `numeric_ri_literal_other_stage_ri_and_inspected_graph_fields`.

- Exact loaded system/module pointer and module GUID, target script identity and path.
- Complete raw rapid-iteration variable/type/byte set on the targeted stage scripts (including interpolated spawn scripts when resolved). Only the exact changed constant is excluded from the post-write comparison.
- The graph reader's node/pin/link/default and supported inline data-interface fields from the first target stage graph. These are canonicalized observations, not complete UObject serialization.
- Before applying, both the changed constant and all other observed state must still match the captured baseline.
- After compilation/readback, all locked observations must match. Unexpected compiler-store churn is a refusal, not silently ignored.

Limits: 512 graph nodes/pins, one megabyte serialized graph observation, depth 48; 4,096 store variables and one megabyte total store bytes per script. Truncated graph/DI observations, reflection text fallbacks, referenced UObject paths inside DI properties and DI/UObject parameter-store entries refuse the snapshot. This conservative profile may reject otherwise legitimate assets.

## Failure and restoration

Strict JSON booleans are required for the guard and its no-save decision. Static switches, bool/enum writes, overridden source inputs and durable save are unsupported. A token without the true guard flag is refused rather than ignored.

On post-write invariant failure the writer attempts the existing target restoration plus complete captured stage-store restoration, recompiles, and verifies the baseline again. `INPUT_INVARIANT_ROLLED_BACK` means the covered observations were restored. `INPUT_INVARIANT_ROLLBACK_FAILED` means restoration could not be verified; stop and inspect. The receipt includes `invariant_error`, `guard_scope_restored`, and `saved:false`.

No generic graph/external-state restoration is promised. Other compile/write failure paths retain their existing error receipts and attempt store restoration, but do not supply this dedicated invariant-recovery certificate. Do not interpret an ordinary failure as a verified rollback.

## Not covered

Batch supplement: `plan_niagara_input_batch` / `apply_niagara_input_batch` retain this bounded guard profile; they do not expand it to a whole-system lock. Native fixtures and real external MCP receipts cover float/int/vec2/vec3/color/vec4/quat/position. The four-type assignment transport tests independently read every component, restore all observed stage inputs (52/54 rows), and verify the disk hash stayed unchanged. Actual server-restart invalidation passed on both trial engines: a live unused plan was refused with BATCH_PLAN_NOT_FOUND after restart under a newly approved analysis, and reader observations stayed unchanged. Build/runtime and transport receipts in the trial root identify the exact DLL; do not treat native in-process JSON-RPC as HTTP MCP acceptance.

Other stages/emitters, exposed defaults, renderer bindings, referenced assets/module-script bodies, source-tree replacement, static/curve/child-literal writers, disk save/reopen, external concurrent writers, durable tokens, effect appearance and performance. Inline DI inspection is not a blanket curve/DI preservation guarantee. A requested whole-system lock needs additional adapters and evidence; it is not implemented by setting this flag.

## Verification

`RuntimeInputGuard.ps1` runs 12 selectors: the new input guard and the existing literal writer, plus simulation metrics, stage audit, Blueprint contracts, session isolation and project-neutral sandbox identity.

The guard fixture uses an in-memory default-stack system; it tests registered read-only capture against a deny-all authoring validator, schema placement/retained writer gate, strict flag validation, save refusal, missing/reused/stale tokens, graph-observation drift, shutdown token invalidation, successful guarded writes and deliberate unrelated-store corruption followed by verified rollback. The fixture explicitly waits for pending native compilation before capturing; the public capture remains read-only and refuses unstable state. It does not save project assets. External MCP transport, real production assets, every numeric type, timeout expiry and every unsupported DI topology remain untested. Build/runtime receipts in the trial root are authoritative; technical tests are not rendered art review.
