# External Material edits and docked editor state

An asset object's successful compile is not evidence that an open Material Editor is displaying it. UE can retain an editable/preview copy. Never resolve that copy by matching a transient object name.

## Supported synchronization sequence

1. Call `Material.get_material_editor_context`. The discovery path includes loaded assets owned by an actual Material Editor, because UE 5.7 docked editors may be absent from `GetAllEditedAssets`.
2. Use `source_asset_path` to identify the durable target and `live_material_path` to diagnose the material returned by its owning editor. Do not infer keyboard focus or assume two similarly named objects share state.
3. Preserve any wanted unapplied tab edits before changing the durable asset externally.
4. After the external edit compiles, call `Material.refresh_material_editor_from_asset` with an approved `analysis_id`, the exact `/Game/` asset path and explicit `discard_editor_changes: true`. This is permission to replace unapplied Custom node Code fields, not a read-only refresh. It does not synchronize topology, inputs, parameter defaults or material settings.
5. The tool resolves the asset's owning editor, matches existing Custom nodes by GUID and copies only Code. It calls `UpdateMaterialAfterGraphChange`, expression-preview refresh, stats refresh and details refresh. It reports `custom_code_matches` and the live material path. It does not create assets or save the package. Runtime testing showed that `NotifyExternalMaterialChange` alone does NOT reload the Custom code into this UE 5.7 editor preview.
6. Re-read context and check graph code and rendered preview. A notification success is NOT a visual success claim.

No automatic refresh was added to generic Python execution: silently replacing an artist's unapplied tab edits would be unsafe.

Full plugin build and docked editor discovery were verified on ExampleProject UE 5.7.4. Code synchronization must also be verified after deployment; source compilation alone is not evidence of editor preview synchronization.

## Runtime evidence 2026-09-20

- Full build succeeded and DLL loaded in restarted ExampleProject UE 5.7.4 (PID 23828).
- Context identifies one open Radial editor and returns durable source path plus editor-owned PreviewMaterial path.
- External asset-only Code revision followed by refresh: `custom_nodes_synced=1`, `custom_code_matches=true`.
- Separate subsequent read: asset and preview SHA256 both `f9c07acb1518d6e2fb2b5f5b082d81990860696f02b98dde96309e8856ea6493`; compiled pixel instructions both 2721.
- Negative test: `discard_editor_changes=false` rejected with `EDITOR_RELOAD_NOT_AUTHORIZED`.
- Automation test sources compile, but the requested MaterialMentor automation suite stayed queued; no automated-suite pass claimed.
- Rendered viewport appearance still requires user visual review. No global exposure or preview profile was changed.
