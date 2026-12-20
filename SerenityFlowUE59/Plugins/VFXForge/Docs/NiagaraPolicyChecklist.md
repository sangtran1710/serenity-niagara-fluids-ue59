# Niagara policy assignment and checklist — UE5.8 lab

`Niagara.assign_niagara_effect_type` accepts asset_path, effect_type_path,
expected_effect_type_path (canonical object path, empty for none), save_asset,
and an approved Knowledge analysis_id. A bound authoring validator is mandatory.
The target must be an existing clean /Game/ Niagara System with no pending
compile. A persisted edit requires a previously saved baseline and no sidecars.
The tool checkpoints the package under Saved/Forge/Tools/Checkpoints/NN_EffectType,
assigns the existing policy, waits for compilation, verifies script compile
statuses and the assigned pointer, then optionally saves. Failure reports memory
and disk recovery separately. It does not create policies, tune scalability,
save unrelated dirty work or claim runtime performance. Backup paths are receipts,
not automatic crash recovery.

`Niagara.audit_niagara_system_checklist` is read-only, requires only asset_path
and optional expected_sim_targets map (emitter name → CPU or GPUCompute).
It never compiles, saves, fixes, moves or assigns anything. There is no score.

| Check | Meaning and limit |
|---|---|
| Effect Type | pass when assigned, warn when absent; suitability is not inferred |
| Bounds | nonzero finite system fixed box is configured; actual containment/dynamic/emitter/component bounds remain unmeasured |
| User parameters | observed User.* count; no universal limit invented |
| Prefix | NS_ only; full project naming/folders remain in Knowledge audit |
| Sim target | compares actual emitter target with explicitly declared role target; unknown without role; stateless data not inferred |
| Persistent IDs/events | compares compiled request with emitter flag; events/payload source routing alone cannot prove requirements; stale/absent compilation is unknown |
| Deprecated modules | checks selected script versions and nested script-backed calls, including disabled calls; missing graphs/versions or limits yield unknown |

Returned check statuses are pass/warn/unknown/not_applicable with a reason and
optional emitter. Pass on configured data does not mean visually reviewed or
production-ready. Inspection is bounded to512 graphs/10000 calls.

Evidence: engine5.8.3 NiagaraSystem::SetEffectType and GetFixedBounds,
FVersionedNiagaraEmitterData::GetScripts, FNiagaraVMExecutableDataId and selected
FVersionedNiagaraScriptData::bDeprecated. Curated guidance consulted:
`D:/02_Learning/vfx-game-playbook/02. VFX Field Guide & Masterclass/Field Guide/05. Production Cases/Niagara Profiling & Lightweight Emitters.md`
(curated, no editor verification metadata): actual performance requires comparable
runtime captures; Effect Type assignment alone is not evidence of savings.
