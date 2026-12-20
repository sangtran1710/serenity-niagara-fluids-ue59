# Houdini Source — editable HIP workflow

Lab implementation, UE5.8.3. Content Browser: right-click one writable /Game folder → Source Art → Create Source → Houdini. Enter a name, Preview, then Create Source.

Creates:
- `_Source/<Name>.hip`, a real blank Commercial H22.0.368 scene, 24 FPS, frames1–120, meters/Y-up. No simulation, geometry, export preset or dependency bundle is authored.
- `_Source/<Name>.houdini-source.json`, with job identity, relative HIP filename, original template version/hash and starter settings. Settings describe the starter only; they are not live measurements after external edits.
- `SRC_<Name>`, an editor-only **Houdini Source** asset with an orange H icon. Distinct from the existing Designer class/export pipeline.
- A creation receipt under Saved/ForgeSourceArt/<JobID>. Partial failures retain files and receipt for inspection; no automatic destructive cleanup.

Existing Source Art placement preferences are respected, including separate_root. The source manifest is project-relative in the link, with its HIP filename relative to the manifest folder. Moving the Unreal shortcut does not move the HIP. Moving source files manually requires repair/relink work; automatic source relocation is not implemented. Deleting the shortcut does not delete the source/manifest. Source files are not runtime assets; only the editor-only link is a UObject.

Double-click / Open in Houdini launches the explicitly configured GUI executable with the resolved source. It does not send commands to an existing Houdini session. Configure the existing local toolchain JSON (Editor Settings → Forge → Source Art → Source Art Toolchain Profile), preserving Designer fields:

```json
{
  "houdini": "C:/Program Files/Side Effects Software/Houdini 22.0.368/bin/houdinifx.exe"
}
```

No executable path is guessed, no shell/file-association fallback, no automatic launch during creation. Missing executable/source/manifest or changed identity returns a visible error. Copy Source Path and Show Source Folder work without configuring Houdini. Source launch in a visible GUI has not yet been exercised; native generation, command preparation and hython reopen are separately verified. Preparation rejects missing profiles and hython/script executables and preserves all existing Designer/profile fields. Actual GUI version/license is the artist's configured environment. Indie/Apprentice conversion to .hiplc/.hipnc is outside this Commercial .hip starter contract.

Agent entry: VFXAssets.houdini_source_job, with action=plan(asset_folder,job_name), create(plan_token), inspect(asset_path). Existing Knowledge gate applies to the entry, including inspection; use an approved analysis_id. Mutations additionally require an authenticated request scope; tokens expire after600seconds and are single-use, bound to the planning session. Preview creates no files. Create never launches Houdini, exports or touches the active HIP. Creation uses the shared Source Art writer lock and rechecks paths/hash/no-overwrite before applying.

Security and recovery: /Game names validated through the existing placement service; project path/reparse checks; bounded manifest; job-id validation; no overwrite; partial receipt. No file transaction/rollback across external edits or user exports is claimed. No Houdini MCP installation or portable studio-node bundle is needed for blank source creation. Integration with live Houdini authoring, export/import, cache/VAT/VDB contracts, dependency closure and visual QA are separate future work.

Checks: VFXForge.SourceArt.HoudiniCreate (isolated lab marker) covers negative paths/session/one-shot/conflicts, source identity/missing file, real saved shortcut, coexistence with Designer scans, Knowledge gating, native UI/asset picker. Hython22.0.368 reloads the actual UE-created HIP. Do not interpret these tests as simulation/art/export validation.

Visual evidence update (2026-10-22): native create form and actual Content Browser tile/icon were rendered and inspected. The previous blank asset-picker capture was a test-harness error: UE5.8 expects virtual source paths, so the fixture now converts the internal /Game folder through ContentBrowserDataSubsystem. A visible nonzero asset tile is asserted; native Open/Copy Path/Show Folder actions are checked. Actual interactive Houdini GUI launch remains unverified; command preparation and real hython reopen are verified separately. No production code workaround was added to the Content Browser.
