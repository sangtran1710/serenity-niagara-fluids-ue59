# Reviewed Niagara Info cleanup (UE 5.8)

Use `Niagara.get_niagara_stack_issues` to read a complete report. Review the
content before passing selected rows to `Niagara.dismiss_reviewed_niagara_info`.
This is an explicit final cleanup action, not an automatic post-mutation filter.

The dismissal request requires:

- `asset_path`: exact `/Game/` Niagara System object path from the report.
- `expected_source_revision`: the report's `source_revision`.
- `reviewed_issues`: 1–128 objects containing exactly `emitter_handle_id`,
  `module_guid`, `issue_id`, `short_text`, and `long_text` copied from reviewed rows.
- `save_asset`: explicit boolean. True requires an already clean package; save
  pending artist changes deliberately before requesting saved cleanup. False
  leaves the dismissal metadata dirty for the artist to save or undo.
- `analysis_id`: normal approved Forge Knowledge analysis, enforced by the registry.

Only native dismissible **Info** without a custom dismiss handler is supported.
Warning/Error, unknown or changed text, stale revisions, duplicate identities,
ambiguous native IDs within one owner, foreign editor data, and incomplete reads
are refused before any dismissal. Emitter handle scope prevents an Info on a
cloned emitter from being dismissed on its siblings.

The implementation executes Niagara's native Dismiss button path with the
system's owned stack editor metadata. It does not select a fix, change module
versions, change graph inputs, or request source compilation/simulation. Non-dismissal source hashes
are checked after the operation. Native dismissals participate in editor Undo.
Reopen the Niagara asset tab to rebuild its visible issue rows; the tool does not
close editors or reset the artist's preview state.

This does not hide every blue UI mark. A mark representing another editor state
must be diagnosed separately. Native stack inspection is distinct from compiler
diagnostics; known transient inspection discrepancies remain visible and are not
silently suppressed by this tool.

Epic may initialize or compile owned transient inspection copies internally.
`compiled:false` describes the absence of a source-asset compile request, not a
guarantee that the engine performs no transient work during inspection.

## Verification

Run `VFXForge.Niagara.ReviewedInfoDismiss.Native` in a marked isolated lab, then
`VFXForge.Niagara.ReviewedInfoDismiss.Reload` in a **fresh process** against that
lab. The fixture uses actual native version notes on two cloned emitters and
retained Warning/Error rows. Never run the fixture writer against production.
