# Niagara feedback — task breakdown and verified scope

This is a project-neutral tooling backlog, not an effect recipe or an art-acceptance score. Work is staged in the existing isolated engine candidates; production plugins/assets are not changed. The user's new request supersedes the historical Niagara baseline stop, but does not authorize overwriting installations.

## Feedback adjudication

The three directions are useful: runtime observability, dependency checks and preservation of accepted inputs. The proposed 7.2/4.8/4.2 scores have no comparable benchmark, measured correction-cycle/time data or defined rubric; they are not engineering evidence. The conclusion that two tools make bad art impossible is false. Simulation correctness and rendered art acceptance remain different gates.

Source-observed existing capabilities:

- `inspect_niagara_components` reads transforms, overrides, reported component world bounds and live particle counts when a initialized Solo system instance is available. Non-Solo/uninitialized count is unavailable/null, not zero. Component bounds can be configured/cached; they are not necessarily measured particle bounds.
- GPU SimCache tools already read finite Position/Velocity/Age/Lifetime rows and population/truncation/time information. They explicitly report `position_local_to_world_applied=false` and whether local space is used. Do not call those positions world coordinates without the correct transform/origin conversion. Rows can be truncated.
- Plain module-input edits already snapshot/restore the targeted rapid-iteration constant, compile, and check the written value. That is not a complete snapshot of other inputs, nested Dynamic Inputs or curve Data Interfaces.
- Native dependency metadata already describes pre/post dependency, SameScript/AllScripts constraint, required version and applicable phase. A generic checker should use this, not classify scripts by guessed display-name keywords.

`NiagaraProductionPlaybook.md` and `TechArtFailureModes.md` are evidence/decision guides, not an aesthetic oracle. The local playbook's bounds recipe is pending runtime verification and version-scoped; the automated-runtime-validation coverage entry is absent. No Vault recipe/trust level is promoted by these isolated tooling tests.

## Task B1 — native declared stack dependencies

Implemented: `Niagara.validate_niagara_stack`, input `script_path` of an exact **stage UNiagaraScript object**, not a module/Dynamic Input script, graph, emitter or system path. This first API checks one selected stage; it is not yet a whole-system linter or an automatic script-path discovery service. Invoke through `call_tool` after describing the running toolset.

The reader follows the stage output's parameter-map chain, refuses cycles/foreign/branched/incomplete chains, and caps visited nodes (4,096), modules (512), per-module dependency lists (128), and evaluated requirements (4,096). It uses the module node's selected script-version data, not the latest version of an unrelated script. Supported facts: SameScript dependency IDs, order, desired enabled state, native `IsVersionAllowed`, and phase masks. Disabled consumers do not impose requirements. Development-only state and missing version metadata remain unknown. AllScripts dependencies remain unknown in this stage-only API.

Receipt fields: exact script/graph paths; ordered module GUID/script/version metadata; dependency IDs, required versions and provider indices; per-check `satisfied`/`unmet`/`unknown`; `unknown_checks_present`, evaluated/unmet counts, dirty-state observation. Status is one of `satisfied_declared_dependencies`, `unmet_declared_dependencies`, `unknown`, or `no_applicable_declared_dependencies`. `success=true` means an audit receipt exists, not the stack passed. No applicable declared dependency is not proof of no missing logic.

No compile/save/reorder/insertion/fix is performed. Normal object loading/PostLoad applies. Count caps are not a universal response-byte budget. `variable_dataflow_checked=false`, `renderer_bindings_checked=false`, `art_accepted=false`: this API does not infer reads-before-writes, static-switch-aware variable histories, solver equivalence, ribbon topology, material visibility, runtime or production quality. Undeclared dependencies remain outside its vocabulary.

Native source references: `Niagara/Classes/NiagaraScript.h` (`FNiagaraModuleDependency`); `NiagaraEditor/Private/ViewModels/Stack/NiagaraStackModuleItem.cpp` (`GenerateDependencyIssues`, selected-version lookup, enabled/order/version rules). The new bounded reader is independent of the existing unbounded stack traversal; cycle protection is not retroactively added to every legacy reader/writer.

B2 native declared cross-stage constraints are now implemented through `validate_niagara_system_dependencies` with an exact `asset_path`. It follows the native per-emitter ordering in `FNiagaraSystemViewModel::GetOrderedScriptsForEmitter`: system spawn/update, emitter spawn/update, particle spawn/update, then enabled simulation stages. Each emitter receives separate ordered-stage receipts and `cross_stage_checks` for `AllScripts` dependencies, including selected version, enabled state, applicable phase and pre/post ordering. Do not replace this ordering with alphabetic names or merge different emitters into one provider pool.

Single-stage receipts still mark `AllScripts` unknown; inspect the additional cross-stage receipt for those requirements. No top-level all-pass certificate is emitted. `cross_stage_status` applies only to declared `AllScripts` checks, not same-stage checks or every possible graph dependency. No enabled emitters yields an explicit empty-context status. Limits: 32 emitters, 32 stages per context, 2,048 modules per context, 4,096 total modules/checks, plus existing stage graph budgets. No compile/save/reorder occurs. Event handlers, branch-aware parameter-map histories, renderer binding/fallback semantics and undeclared dependencies remain unverified. For example, UE 5.8 `NiagaraRendererRibbons.cpp` has a separate single-ribbon generation path when `HasRibbonIDs()` is false; absence of explicit RibbonID alone is not proof that no ribbon can render.

## Task A — time-indexed simulation audit (CPU/GPU bounded profiles implemented)

Reuse existing count/readback backends rather than creating a parallel simulation driver. Needed additions:

1. Source/target identity and an explicit observation contract: live component vs owned preview, CPU/GPU, transform/local-space/LWC origin, reset policy, actual simulated age and requested sample times.
2. Bounded sample sequence (initial, 0.5 s, 1.0 s by default) reporting actual sample age, timeout/cleanup, warmup and whether each field was measured. Do not freeze/tick/reset user actors without explicitly authorized scope.
3. Full-population finite position bounds, mean speed and maximum speed. Mean velocity can cancel to zero for a fast radial field and must not be used alone as a stationary-motion verdict. Never compute population statistics silently from a truncated row prefix.
4. User/brief-supplied acceptance thresholds with units and per-time expectations. Zero particles can be correct after a one-shot effect ends. Missing/incomplete data is unknown, not a failed art verdict.
5. Camera/material-aware screen coverage is a separate rendered evidence check. Projected quad size, active count and component visibility flags are not actual visible alpha coverage. The audit must not claim coverage without the required measurement.

The [simulation audit](NiagaraSimulationAudit.md) now supports queued/pollable CPU continuous timelines (including step zero), GPU independently restarted samples, actual system-age verification, full-population center bounds/mean/max speed and explicit caller-supplied thresholds. CPU uses native private-preview LWC position/vector conversion. GPU retains native simulation coordinates. Neither profile is a live-world/cohort/rendered-coverage or art certificate. Per-time contracts and the remaining items above are not silently certified.

## Task C — preservation of accepted inputs (first bounded adapter implemented)

Do not add a boolean flag that claims to freeze all inputs while only checking rapid-iteration bytes. The contract must distinguish authored sources from compiler caches and derived values:

1. Define exact asset/emitter handle/stage/module identity, an observation revision, the allowed changed source paths and accepted invariant paths.
2. Snapshot authored literal/source-tree/static-switch state and supported curve/DI payloads, plus accepted user-parameter/renderer bindings when in scope. Record unknown/unsupported coverage; refuse a requested full lock when coverage is incomplete.
3. Preflight stale state, apply only the allowlisted edit, then re-read all locked authored invariants. Compiler cache churn and intentionally derived values must not be mistaken for unrequested authored edits.
4. On mismatch, restore the supported snapshot, verify restoration and refuse save/acceptance. Failure to restore is a separate error, never success. Source edits, curve edits and renderer edits need their own bounded adapters.
5. Preserve the accepted visual review record too. Numeric/source preservation cannot guarantee that a frequency change leaves perceived shape/opacity unchanged. Reopening an art invariant needs the owner decision, not only a successful code check.

The first [numeric input guard](NiagaraInputGuard.md) now captures a single-use checkpoint, refuses stale state, compares unrelated target-stage rapid-iteration bytes and inspected graph fields after a numeric literal write, and verifies recovery on invariant failure. It explicitly requires an in-memory edit; static/source/curve/renderer/full-system preservation and durable save remain pending. No full-lock certificate is implied.

## Deployment and evidence boundary

The B1 tests use transient scripts/graphs and a bound deny-all authoring validator to prove read classification. They cover satisfied dependencies, disabled/absent/wrong-order/wrong-version providers, unknown metadata, cross-stage unknown, phase masks, input validation, cycles and preservation. They do not prove external transport invocation, real production-module metadata quality, variable dataflow, GPU simulation or art acceptance. Follow the separate build/runtime receipts; no production installation is implied.

2026-10-09 isolated Win64 verification: UE 5.8.3 build 22 succeeded in 11.792 seconds, runtime feedback 03 passed 9 selectors without test warnings/failures in 22.738 seconds. UE 5.3.2 build 38 succeeded in 8.595 seconds, runtime 18 passed 9 selectors (4 successes + 5 successes with retained older fixture warnings, zero failures) in 16.908 seconds. The new StackAudit selector has zero warnings/errors on both. Original plugin audit: 637 entries, delta 0. Native MCP `list_sessions` returned an empty session list; no real-asset or external-transport audit is claimed.
