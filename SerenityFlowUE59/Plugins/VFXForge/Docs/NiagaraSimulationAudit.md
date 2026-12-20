# Niagara simulation audit — CPU timeline and GPU private-preview samples

The optional `motion_trace` profile now adds persistent-ID CPU trajectories and an exact editor-world clone context. Its contracts, budgets and limitations are in [02_MotionAudit.md](02_MotionAudit.md). The legacy profiles below remain unchanged; their lack of cohort tracking does not describe the new motion profile.

This bounded implementation of feedback Task A measures CPU/GPU simulation data, not visual quality. CPU has a continuous owned-preview timeline including activation time zero. GPU retains independent restarted previews. Explicit brief thresholds are supported; live-actor sampling, persistent-ID cohorts and rendered screen coverage are not certified.

## Agent workflow

1. Confirm the bridge's selected host project and describe `Niagara`. Read the exact system object path, emitter display name and emitter handle GUID. The audit requires an exact `/Game/` object path and display name; package/unique-name aliases are not accepted.
2. Ensure the emitter/system is already compiled, ready and hydrated using the existing tools. CPU sampling requires every enabled emitter in the system to be CPU; mixed systems refuse rather than silently running GPU work through the CPU adapter. Audit does not compile, change simulation target/bounds, wait for shader compilation or save assets. Real rendering availability is required; NullRHI is not a supported runtime fixture for this profile.
3. Call `audit_niagara_simulation` through `call_tool`:

```json
{
  "asset_path": "<exact system object path>",
  "emitter_name": "<exact handle display name>",
  "expected_emitter_handle_id": "<inspected GUID>",
  "sample_steps": [15, 30]
}
```

4. The initial receipt reports `state=queued` and `job_id`. `success=true` is queue acceptance, **not measured success**. Call `poll_niagara_simulation_audit` with `{"job_id":"<returned token>"}` until `state=finished` or `failed`. Poll success only means the token was found.
5. Inspect `result.status`, `all_samples_captured`, `requested_ages_verified`, per-sample error/cleanup/preservation fields and population metrics. `finished` means a receipt was produced, not that all measurements succeeded or art passed. Do not tune a system automatically from a missing/error field.

One process-local audit slot is retained. A new completed-job replacement invalidates the old token. Pending/running work refuses a second audit. There is no durable journal or restart recovery. Module/engine shutdown removes a queued ticker; an already-running GPU flush cannot be interrupted. The public MCP facade queues capture onto the core ticker outside named GameThread request processing. The direct synchronous C++ helper exists for native tests, not the public transport path.

## Sampling contract

GPU: each sample starts and destroys a **separate privately owned preview** using the existing GPU SimCache backend. `sampling_mode=independent_private_preview_restarts_not_continuous_timeline`. Random non-deterministic emitters can produce different populations per restart.

CPU: a single owned preview advances cumulatively, with no restart between samples. `sampling_mode=continuous_single_private_preview`. It reads the exact emitter handle's current CPU dataset through the version-specific engine adapter (`GetData` in UE 5.3; `GetParticleData` in UE 5.8).

Neither profile resets/ticks the user's live actors or touches the editor world. Both report `same_particle_cohort=false`: births/deaths and persistent particle IDs are not tracked. Continuous system advancement does not imply per-particle trajectory matching.

Step size is fixed to 1/30 second. Default steps 15 and 30 request manual advancement of 0.5 and 1.0 seconds. Optional `sample_steps` must be 1–3 strictly increasing integers within 0…30. CPU supports `[0,15,30]`; GPU explicitly refuses zero (`GPU_ZERO_STEP_UNSUPPORTED`). CPU activation age can still be affected by warmup: actual controller age is measured, not fabricated.

Existing `simulated_time` remains the manual step-count × delta-time receipt for backward compatibility. New `actual_system_age` is read from the controller before teardown. Each sample separately reports `system_age_matches_requested_time` within 0.001 seconds. Warmup, fixed-tick behavior or timing effects can invalidate that alignment; inspect actual age instead of assuming manual advancement equals age. This is **system** age, not each emitter/particle's age.

Queue execution must start within 30 seconds/60 callbacks and outside the named task pump. Sample batches check a 60-second budget before each capture and report overshoot. The existing backend checks its 20-second pre-step deadline. Neither bound can interrupt an in-flight render/GPU flush, so these are not hard wall-clock execution limits. The callback can occupy the game thread during measurement; use bounded diagnostic batches rather than continuous monitoring.

## Full-population metrics

The backend reads all Position/Velocity/Age/Lifetime arrays and validates their lengths/finiteness before reporting rows. `population_metrics` is calculated from the **complete position/velocity arrays before row-response truncation**. The audit requests one raw row for small transport payloads and then removes the row list; it does not estimate population statistics from that row.

Metrics:

- `population_count`, `full_population_measured`;
- actual particle-center bounding box min/max/extent, not component fixed/cached bounds and not geometry bounds expanded by sprite/mesh/ribbon size;
- `mean_velocity` vector, `mean_speed` and `max_speed`;
- explicit coordinate/velocity space, units, empty/nonfinite/overflow/budget status and `rendered_coverage_measured=false`.

Opposite fast velocities can have zero mean velocity; mean speed is the magnitude average and must not be replaced by the magnitude of the mean vector. Nonfinite data is refused, not filtered. Metrics are capped at 1,000,000 particles, with matching attribute lengths. If metrics fail or exceed their budget, the legacy raw capture remains available but marks metrics unavailable; audit reports incomplete instead of silently using a subset. Existing raw backend allocation costs still apply before metric reduction.

GPU positions use native `ReadPositionAttribute(..., bLocalSpaceToWorld=false)` behavior; GPU velocity attributes are not transformed. CPU positions and velocities use native `GetLWCSimToWorld(bLocalSpace)` with position/vector transforms, respectively, in an identity private preview. CPU reports `private_preview_world_native_lwc_sim_to_world`, with centimeters and centimeters/second. These receipts must not be reused as live-actor world-space measurements. No arbitrary actor transform, non-uniform scale or gameplay scene-origin fixture is certified here.

The pure reducer can represent an empty measured population with zero count and null speed/bounds. The existing GPU backend still returns `EMPTY_CAPTURE` for empty captured frames; this milestone does not rewrite that contract. Audit then reports incomplete and preserves the backend refusal. An empty one-shot effect at a late sample can be correct; incomplete/empty is not an art-failure verdict.

## Optional brief thresholds

Add an optional `thresholds` object, for example:

```json
{"metric_space":"private_preview_world","population_min":0,"population_max":100000}
```

Supported criteria: integer `population_min`/`population_max` (0–1,000,000), finite nonnegative `mean_speed_max`, `max_speed_max`, and `center_extent_max`. At least one criterion is required; unknown keys, wrong types, fractional population counts, inverted min/max and unknown coordinate spaces refuse. CPU requires `metric_space=private_preview_world`; GPU requires `native_simulation`. Bounds criterion uses the largest particle-center AABB half extent, not renderer geometry or distance from origin.

Every supplied criterion applies to every requested sample. Different per-time contracts are not supported by this profile. Queue normalization copies threshold scalars; later caller changes do not alter the queued request. Missing metrics remain `unknown`, not zero. Empty CPU count can pass a zero minimum, but empty speed/bounds remain unknown. Measured violation yields `failed`; otherwise missing samples or age misalignment yields `unknown`; only complete aligned data can yield `passed`. Without thresholds, status is `not_requested`. Inspect `threshold_checks` and capture/cleanup fields as well as the aggregate status.

`screen_coverage_measured=false`, `art_accepted=false` even when thresholds pass. There is no universal minimum count, maximum speed/bounds or art score. Count/center bounds/speed cannot settle alpha coverage, material visibility, scene collision behavior, perceived shape, hierarchy or readability.

## Validation and remaining work

The math fixture checks radial cancellation vs mean speed, complete-array reduction beyond row caps, bounds, missing/nonfinite attributes, empty-population semantics and strict sample-plan validation. The extended native GPU fixture reads finite attributes, checks population metric count, validates actual ages at 0.5/1.0, preserves simulation target/fixed bounds/dirty state and verifies teardown. The asynchronous fixture checks queued-not-measured receipts, single-slot refusal, queued cancellation, immutable normalized requests, core-ticker completion and asset preservation.

These fixtures are isolated native Editor-Cmd/D3D12 tests, not acceptance of a production effect. CPU tests cover one continuous timeline, activation/0.5/1.0 ages, full populations, teardown, dirty-state observation, exact identity and explicit threshold coordinate refusal. Threshold fixtures include null/empty metrics, numeric/type/schema rejection, failures and age-alignment uncertainty. Remaining: cohort sampling when required, supported empty GPU frames, live-world conversion fixtures, per-time thresholds, rendered coverage and external transport/production-effect evidence. Task C full-source preservation and Task B full variable dataflow remain separate. No Vault recipe/trust status is promoted.

2026-10-09 Win64 results: UE 5.8.3 final build 25 succeeded in 27.321 seconds; real-RHI GPU audit 02 passed 6 selectors without test warnings/errors in 32.623 seconds; NullRHI regression 02 passed 10 selectors without test warnings/errors in 21.219 seconds. UE 5.3.2 build 39 succeeded in 17.938 seconds; real-RHI GPU audit 01 passed the same 6 selectors without test warnings/errors in 56.671 seconds; NullRHI regression 01 passed 10 selectors (5 successes + 5 successes with retained older Blueprint fixture warnings, zero failures) in 19.067 seconds. Original plugins unchanged; no production deployment or visual acceptance.
