# CPU native contact audit

Lab candidate. Extends the existing asynchronous `Niagara.audit_niagara_simulation` / `poll_niagara_simulation_audit` pair. It observes native events and persistent-ID samples; it never edits FX or grants art/performance approval.

```json
{
 "asset_path":"<inspected exact /Game/ system object>",
 "emitter_name":"<inspected exact display name>",
 "expected_emitter_handle_id":"<inspected handle GUID>",
 "motion_trace":{
   "step_count":120,
   "step_seconds":0.008333333333333333,
   "native_collision_events":true,
   "component_path":"<optional exact editor level component>",
   "expected_world_package":"<required with component_path>"
 }
}
```

Omit both source fields to use an owned preview world. For Scene Geometry, use the exact editor component/world pair; the owned clone uses that world's geometry and copied transform/parameters/seed. A private preview contains no copy of the level geometry. Authored analytical planes remain analytical: this tool never converts collision mode. Native CPU-only system, persistent IDs, compile-ready/hydrated data and enabled native modules ordered Collision → SolveForcesAndVelocity → GenerateCollisionEvent required. This profile recognizes UE5.8 standard CollisionEvent compiled fields, not arbitrary/custom event semantics. Unsupported layouts refuse.

## Scheduling and preservation

Native CPU async queries must be dispatched before the world's FinishAsyncTrace phase. Clone steps run in `OnWorldPostActorTick`, not in an arbitrary core-ticker or HTTP task. The core ticker only monitors/cleans up. Owned private worlds may be ticked by the job; a live editor world is **never** manually ticked by the tool. If it does not supply actor ticks, measurement returns CONTACT_WORLD_NOT_TICKING/timeout rather than pretending queries ran. Editor viewport/world updates must be active. Do not edit the source context during measurement.

The source component is never advanced, reset, paused, hidden or reconfigured. The hidden, renderer-disabled transient clone is force-solo with its automatic tick disabled. Original transform/active/tick/visible/parameter bytes/seed, world/package dirty state and source fingerprint are checked; natural changes to a source that finishes during sampling can conservatively abort. Source population, owner actor/attachment state, runtime emitter-isolation settings and external object/time dependencies are not reproduced. Non-unit local emitter scale, PIE/game worlds, SimCache sources and unsupported profiles refuse. Cleanup/cancellation removes the world delegate and owned clone; neither publishes nor saves assets.

## Measured output

Queue success means queued. Poll must finish with a successful result. `contacts.json` under `Saved/Forge/Tools/Tests/ContactAudit/NN_CpuContact/` contains full reduced motion timeline, representative ID trajectories, every retained native contact observation and bounded followup samples. The response includes three contact examples with only first/middle/last followup samples; use data_path for complete data.

Each observation records exact native payload ID (Index+AcquireTag), event origin, normal, outgoing velocity, raw incoming velocity and collision-counter field. It joins the same ID to prior/current tick buffers where available. A killed/missing particle can have a valid event without a usable adjacent pair; that remains explicitly unavailable. Event origin is the native particle/event position, **not certified geometric surface impact position**. Event time is the observed system age, not a reconstructed subframe hit time or corrected async-query timestamp.

Native incoming velocity can be zero/unpopulated in real UE5.8 fixtures. Raw event-derived ratios remain null when there is no closing component; never substitute a guessed incoming velocity. Separately labelled adjacent-tick ratios compare before/after velocity projected onto the event normal/tangent. They include intervening forces/solver changes and query latency. Neither ratio is a recovered restitution/friction coefficient.

Asset-stored collision inputs are recorded separately in authored_collision_input_sources with their provenance. Hidden/activity-null and linked inputs are not certified active/resolved runtime values. Scalar configured_restitution/configured_friction remain unknown rather than inferred from motion. Inspect the active source trees and component values when comparing configuration.

Counter zero is valid but treated as unavailable. Positive repeated native ordinals are deduplicated; observations with no available ordinal are retained per event tick. distinct_contact_events is the deduplicated **event observation count**, not a guaranteed count of distinct physical impacts. Any subsequent event for that ID or disappearance censors the previous followup.

Post-event motion is tracked for at most0.5s: tangent speed/change, signed distance to the event reference plane and projected tangent path. Projected path can include flight. A contact-band candidate requires abs reference-plane distance<=2cm and abs normal speed<=20cm/s; path segments count toward candidate-band path only when both endpoints qualify. This is a declared heuristic, not a persistent contact manifold or proof of friction-only acceleration. Gravity on slopes, drag, collision corrections and other modules can affect all measured changes.

## Budgets and validation

Existing motion bounds apply:1..240 steps,1/240..1/30s,10k particles/frame,200k observed particle rows. Additional cap512 event rows,0.5s followup,25s running timeout and99 retained output folders. Budget/identity/normal/schema/time/context failures refuse; no silent population sampling. Native tick/flush/file-write work cannot be interrupted mid-call. Source completion/loop/ID resets may be unsupported. Only the first8 ID trajectories are illustrative; full populations drive reduced statistics.

Controlled real WorldStatic box fixtures cover floor, wall, a25-degree slope and three stair steps, each with an independent reference trace and an empty-geometry negative control. Fixture worlds are pumped by test code only. These tests do not certify every production map, moving surface, trace channel, mesh collision preset or gameplay network context. Landing pilot measures a Saved-only asset copy with its existing analytical collision configuration; it is not Scene Geometry acceptance of the production FX.
