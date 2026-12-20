# Niagara Asset Library

Target: the isolated UE 5.8 project. This is an asset-library foundation, not full runtime support for every Niagara subsystem.

## Tools

`Niagara.inspect_niagara_asset`: read-only; `kind` and `asset_path` required. Does not dirty packages.

`Niagara.create_niagara_asset`: native factory initialization or compatible template duplication. Requires `kind`, `asset_path`, explicit `save_asset`, and the registry's approved `analysis_id`. Destinations must be under `/Game/`; existing packages are never overwritten. No modal factory configuration dialogs.

| Kind | Creation | Inspection / remaining scope |
| --- | --- | --- |
| `parameter_collection` | Native collection factory or template | Serialized configuration; no parameter editing, binding or runtime value API yet |
| `parameter_collection_instance` | Requires `parent_collection_path`, or a parented instance template | Serialized configuration; no override authoring API yet |
| `parameter_definitions` | Native definitions factory or template | Serialized variables/metadata; no subscription or propagation API yet |
| `data_channel` | Requires configured `template_path` with a channel implementation | Serialized schema/configuration; no runtime publish/read/write API yet |
| `simulation_cache` | Native empty cache or template | Validity, system identity, frame/emitter counts and time range; no buffer readback, recording or playback API yet |
| `validation_rule_set` | Empty rule set or template | Serialized instanced rules; no rule editing/execution API yet |
| `module_script` | Native script factory or matching-usage template | Identity; use `inspect_niagara_script_graph` for nodes |
| `function_script` | Native script factory or matching-usage template | Same; no standalone graph authoring API in these two tools |
| `dynamic_input_script` | Native script factory or matching-usage template | Same; creating a skeleton does not compile useful logic |

Emitter/System tools and the separate `inspect/create/update_niagara_effect_type` tools remain in place. Cascade is intentionally excluded.

## Examples

Read:

```json
{"kind":"parameter_collection","asset_path":"/Game/Research/NPC_FX.NPC_FX"}
```

Create an instance:

```json
{"kind":"parameter_collection_instance","asset_path":"/Game/Research/NPCI_FX","parent_collection_path":"/Game/Research/NPC_FX.NPC_FX","save_asset":true,"analysis_id":"<approved analysis>"}
```

Clone a configured channel:

```json
{"kind":"data_channel","asset_path":"/Game/Research/NDC_FX","template_path":"/Game/Templates/NDC_Configured.NDC_Configured","save_asset":true,"analysis_id":"<approved analysis>"}
```

Template duplication copies native instanced children, but retains external asset references. It is not a dependency migration or a guarantee of reference independence. Script templates must have matching usage.

## Inspection limits

Configuration readback is reflection-based, not a reconstruction recipe: 128 properties/object, 32 array elements, 2048 text characters/value, two nested object levels, and a shared 512-entry budget. Check `properties_truncated`, `elements_truncated`, `text_truncated`, `depth_limited`, and `configuration_budget_exhausted`. Omitted/truncated fields are **unknown**, not empty. Runtime values, soft-reference resolution and complete nested struct semantics are not verified by text readback. Scripts and caches deliberately avoid generic configuration dumping.

## Research workflow

1. Confirm active session/project/version; refresh `describe_toolset("Niagara")` after restart.
2. Inspect existing examples first. Never edit engine assets or research evidence files through these creation tools.
3. Use a dedicated research destination and an approved mutation analysis. Create/clone and inspect the result.
4. Separate factory/template validity from authored behavior. Test the missing runtime operations through the engine's established workflows before documenting behavior as verified.
5. Record source paths, external dependencies, engine version, exact arguments, returned limitations, save/compile outcomes and runtime evidence. Report unsupported operations as gaps; do not substitute an empty asset for a functioning subsystem.

## Verification

Automation: `VFXForge.Niagara.AssetLibrary` tests native factories, inspection, configured-channel duplication, parent requirements, script usage checks and invalid/duplicate destinations using disposable in-memory fixtures. Build/live results must be recorded separately after running; asset factory tests do not establish simulation correctness or production performance.

### Recorded run — 2026-10-02

- UE `5.8.3-58210709+++UE5+Release-5.8`, Win64 Development Editor: build succeeded (one source compilation error corrected before the final build).
- `VFXForge.Niagara.AssetLibrary` and `VFXForge.EffectType.CreateInspectUpdateSafety`: both Success; automation exit code 0. Log: project `Saved/Logs/NiagaraAssetLibraryValidation.log`.
- Asset Registry emitted warnings during disposal of test-owned saved fixtures. The tests assert file deletion; no research or production asset was deleted. These warnings are not runtime behavior verification.
- Restarted the target project and confirmed both tools in the live schema. Live `inspect_niagara_asset` on `/Niagara/Modules/Collision/Collision.Collision` returned Module usage and `package_dirty:false`.
- Live creation was not exercised through an approved knowledge analysis; mutation coverage here is native automation, not an end-to-end live authoring session. No rendering/performance verification was performed.
