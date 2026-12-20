# Niagara Effect Type tools (UE 5.7)

Registered in the `Niagara` toolset:

- `inspect_niagara_effect_type`: read policy, full editable system/emitter scalability structs, significance handler class, validation rule classes and rule-set references. Read-only; no Knowledge approval required.
- `create_niagara_effect_type`: create a new `/Game/` asset, optionally duplicate `template_path`. Existing packages are refused.
- `update_niagara_effect_type`: partial edit of an existing `/Game/` asset. This changes shared policy for every system referencing it; inspect references before editing production assets.

Creation/update require `asset_path`, nonempty `settings`, explicit `save_asset`, and approved `analysis_id` in an active editor. False leaves the result unsaved in memory. Validation uses a transient draft; invalid requests do not modify the original. Save failure restores in-memory values; inspect disk/logs before retrying.

## Supported settings

- `update_frequency`: SpawnOnly, Low, Medium, High, Continuous.
- `cull_reaction`: Deactivate, DeactivateImmediate, DeactivateResume, DeactivateImmediateResume, PauseResume.
- `allow_culling_for_local_players`: boolean.
- `significance_handler`: none, distance, age. Omit to preserve a custom handler.
- `system_patches`: indexed patches with native case-sensitive keys `bCullByDistance`, `MaxDistance` (cm), `bCullMaxInstanceCount`, `MaxInstances`, `bCullPerSystemMaxInstanceCount`, `MaxSystemInstances`.
- `emitter_patches`: indexed patches with `bScaleSpawnCount`, `SpawnCountScale`.

Each patch is `{ "index": 0, "values": { "bCullByDistance": true, "MaxDistance": 5000 } }`. An index equal to current entry count appends an engine-default entry; indices cannot skip entries or repeat. Maximum 32 patches and writable indices 0–31. Counts must be whole, nonnegative numbers; other numbers finite and nonnegative. Zero is accepted and may cull everything when enabled: values are not performance recommendations.

Readback structs use Unreal JSON converter naming (for example `maxDistance`); patch keys above intentionally use native property names. Inspect `system_scalability.settings` and `emitter_scalability.settings` for entry order before patching.

Platform filters, quality tiers, visibility, global-budget ramps, proxy settings and validation rules are **read/preserve only** in this version. A template copy retains these and duplicates instanced objects. New entries use engine defaults, not inferred platform tiers. No automatic Niagara System assignment, shader graph generation or performance tuning occurs. Validation-rule internals/custom handler internals are not expanded by inspection.

## Validation

Automation group: `VFXForge.EffectType`. Test fixtures are isolated from client/example assets. Build and readback validate tooling, not visual quality or runtime culling behavior; representative scene profiling is still required before production policy rollout.

Validated on UE 5.7.4 / Win64, 2026-09-19: non-UBA editor build passed; `CreateInspectUpdateSafety` passed (create, partial update, invalid-input atomicity, non-project write refusal, duplicate refusal, template/handler duplication, save-to-disk and Knowledge read/write gates). Test-owned saved fixtures are removed. The test log contains an asynchronous Asset Registry cleanup warning after fixture deletion; no fixture files remain. Save-failure rollback and interactive Undo are implemented but not fault-injection/UI tested. No production System assignments were changed.

Native bridge inspection in ExampleProject confirmed `/Game/NiagaraExamples/EffectTypes/NET_NDC_Burst.NET_NDC_Burst`: Continuous, DeactivateImmediate, age significance, five system entries and three emitter entries; `package_dirty=false`. Pre-extension binaries are backed up in the project's `Saved/EffectTypeBackup_20260919` directory.
