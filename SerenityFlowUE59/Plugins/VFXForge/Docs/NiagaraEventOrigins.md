# CPU event-origin verification

This extends existing tools; it is not an art or performance certificate.

## Workflow

Verify the project/session, then inspect the system. Request validate_niagara_system_dependencies with report_mode:"summary". Use source_checkpoint, NOT source_revision, for set_niagara_emitter_persistent_ids; use the inspected emitter_version_guid. The writer requires approved Knowledge analysis_id, a system-owned CPU emitter and matching version/checkpoint. save_asset:true refuses. It changes no parent asset.

Add GenerateDeathEvent to ParticleUpdate, then a SpawnedParticles handler and ReceiveDeathEvent to the receiver's exact ParticleEvent[usage-id]. Read cached_update_event_generators after a healthy compile to obtain the event name and typed payload fields. Independent fallback births must be disabled before origin measurement.

```json
{"toolset_name":"Niagara","tool_name":"set_niagara_emitter_persistent_ids","arguments":{"asset_path":"/Game/Effects/NS_Effect.NS_Effect","emitter_name":"Parent","expected_revision":"<source_checkpoint>","expected_version_guid":"<emitter_version_guid>","requires_persistent_ids":true,"save_asset":false,"analysis_id":"<approved-analysis-id>"}}
```

```json
{"toolset_name":"Niagara","tool_name":"audit_niagara_simulation","arguments":{"asset_path":"/Game/Effects/NS_Effect.NS_Effect","emitter_name":"Parent","expected_emitter_handle_id":"<source-guid>","event_origins":{"child_emitter_handle_id":"<receiver-guid>","event_name":"<compiled-event-name>","event_position_attribute":"<verified-position-field>","event_parent_id_attribute":"<verified-ID-field>","step_count":240}}}
```

Poll poll_niagara_simulation_audit with the returned job_id. Queued success is not measured success. Inspect matched_birth_count > 0, max_error_cm, source_checkpoint_preserved and cleanup_ok. Apply the brief's tolerance explicitly; measured success can legitimately report an excessive error.

## Supported scope and refusal

One private CPU preview, 1/240-second steps, at most one second and 100,000 observed births. Exactly one receiver handler, one child per event, same local/world space, no regular births. Native event row execution order pairs with the newly appended child birth cohort, including the parent's full NiagaraID. Reference position is the event payload at emission, not the previous live parent frame or nearest neighbour. Position/Vector3f payload positions and NiagaraID identity are supported.

All observed births are measured; evidence includes only the first 64 rows, with explicit truncation. No births, unsupported mapping, random/multi-spawn handlers, GPU events, foreign identity and wrong payload type refuse. No compile/save or live actor reset occurs during the audit. No screen-space or frame-time evidence is provided.

## Recovery and evidence

Turning IDs off while a module requires them can fail native compile. The writer returns COMPILE_ERRORS, native messages, rollback_value_restored and rollback_compile_clean. Failed restoration is a blocker, never success. Preserve a baseline; save only the accepted healthy system.

An event stage must own a fresh InputMap root, as in Unreal's native editor. Sharing the update root compiled but produced VectorVM dataset assertions in both lab engine versions. The repaired runtime fixture verifies actual event births.

Native selectors: VFXForge.Observation.PersistentIdWriter and VFXForge.Observation.EventOrigins. Tests cover origin matching, intentionally displaced children above tolerance and payload/identity refusal. Build/test receipts and real-target acceptance are separate; consult the current lab report.
