# Source Art Import/Update automation

The user authorized a structured equivalent of the Content Browser Import/Update
action. This adds two explicit MCP steps on the existing native import service;
it does not automate right-click UI or introduce a second importer.

1. `VFXAssets.preview_source_art_import(asset_path, export_receipt)` returns a
   session-owned10-minute plan, target_path, image_sha256, manifest_sha256,
   render_warnings and diff. It writes no texture and grants no approval.
2. Within an authorized user task, call `approve_source_art_import` with that
   plan_token, the three exact reviewed identity fields,
   acknowledge_render_warnings and approved Knowledge analysis_id. This marks
   only that plan approved, writes no texture, and cannot approve CLI warnings.
3. `apply_source_art_import(plan_token, analysis_id)` uses the same service as
   the native menu: revalidates source/dependencies/manifest/receipt/target,
   handles create or same-object update, checkpoints updates and saves. The plan
   is consumed; restart/session loss/expiry requires a fresh preview.

Both new steps require a bound Knowledge gate. Wrong session, review identity,
missing warning acknowledgement, unapproved or stale plans fail explicitly.
Apply returns actual status, asset path, receipt, backup and separate memory/disk
recovery outcomes, including failures. Render/visual correctness is not implied.
Changed plans require preview and review again; there is no blanket auto-approve.
Existing human menus remain available. Designer launch/close/reload, warning
allowlists, source relocation and Editor Preferences are unchanged and are not
authorized by these tools. Future context-menu operations need their own bounded
service/API contract rather than a generic menu-click or arbitrary action tool.
