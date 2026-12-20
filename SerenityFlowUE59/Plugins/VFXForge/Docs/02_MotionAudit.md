# CPU Motion Audit

Optional native contact correlation is documented in [03_ContactAudit.md](03_ContactAudit.md). The original motion-only profile described below retains its separate synchronous sampling/kinematic limits.

Extends `Niagara.audit_niagara_simulation` / `poll_niagara_simulation_audit`; existing timeline, GPU and event-origin modes remain unchanged. Lab candidate, not deployed.

```json
{
 "asset_path":"<exact inspected /Game/ system object>",
 "emitter_name":"<exact inspected display name>",
 "expected_emitter_handle_id":"<inspected handle GUID>",
 "motion_trace":{
   "step_count":120,
   "step_seconds":0.016666666666666666,
   "component_path":"<optional exact editor level component>",
   "expected_world_package":"<required with component_path>"
 }
}
```

Omit both component/world fields for an identity private-preview world. With the pair, Forge registers a hidden transient CPU clone in that exact editor world, copying transform, scalar/object overrides (data interfaces by value), and component seed offset. It never advances/resets the user's component or world. No compile, save, authored persistent-ID change, FX edit or Lab publication. No PIE/game worlds or SimCache source. External object state, actor time, asynchronous traces and gameplay fidelity are **not certified** by synchronous manual ticks. The source actor's render state is not needed for measurements.

CPU-only system, target emitter enabled with authored Persistent IDs, hydrated and compile-ready required. Missing ID/Position/Velocity, duplicate/reappeared identities, reset ages, nonfinite data, native age mismatch, unsupported world/identity or preservation failure refuse. Age and SpriteSize are optional; availability counts and null distributions prevent invented zeros. Index plus AcquireTag defines identity; native buffer row indices are never matched. Temporary bounds and seeds of user assets remain unchanged.

Bounds:1..240 ticks; integration step1/240..1/30s; at most10,000 particles/frame and200,000 observed rows;15s sampler timeout checked between native ticks. A native tick/render flush cannot be interrupted mid-call. Budget violation returns failure, not a sampled-population success. The mode cannot combine with `sample_steps`, `thresholds` or `event_origins`.

Output: queue success only means queued. Poll result success returns three summary frames and local `data_path` / `raw_data_path`; no huge arrays transported. `motion.json` contains all per-frame population distributions and8 illustrative persistent-ID trajectories. `particles.json` contains **every observed row** with exact numeric position/velocity, identity and optional age/size, for deeper analysis. Both are bounded JSON under `Saved/Forge/Tools/Tests/MotionAudit/NN_CpuMotion/`; no image generation or unrelated cache cleanup. Capacity99 folders refuses rather than overwrites. Owner can remove retained outputs deliberately.

Metrics: min/P10/median/P90/max with linear interpolation for speed, particle age, raw SpriteSize max/min axes, matched acceleration magnitude, signed speed change, displacement and direction change; counts of matched/new/disappeared IDs and upward velocities; center world AABB and **world-axis** extent ratio; velocity angle around nonzero mean velocity. Full populations drive statistics; eight representative paths are first encountered IDs sorted numerically and must not be used as a statistical sample. Newly observed/disappeared IDs are observation boundaries, not spawn/death event callbacks. Between-tick lives are invisible. Initial sample is after one integration tick.

SpriteSize dimensions are raw authored units, **not measured rendered streak length**: renderer alignment, local/world scale, material UV, motion blur and projected pixels are not included. Distribution changes may reflect births/deaths; use matched trajectories for same-particle conclusions. A world-axis extent ratio is orientation-dependent, not principal-axis anisotropy or art judgment.

Collision causality/normal, bounce restitution and friction remain unknown in this mode: velocity reversals alone do not establish those causes. Run the separate explicit native event-origin audit when its one-to-one contract is supported. CPU/GPU frame cost and artistic quality are separate. Finite measured motion is not production acceptance.
