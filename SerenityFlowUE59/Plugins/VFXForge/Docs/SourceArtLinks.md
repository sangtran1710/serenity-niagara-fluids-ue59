# Source Art links — UE 5.8 lab, partial implementation

Current lab source includes Create Source -> Substance Designer, shortcut
icon/thumbnail, Open in Designer, Show Source Folder, Copy Source Path, Export
Headless, Review Export Warnings and Import/Update Outputs. Import shows diff and
requires human confirmation before approval/apply/backup. Diagnostic review is a
separate human action, not automatic approval. Native tests and sampled live MCP
passed; rendered/click UI and the full production matrix remain pending.
No TechLab deployment is authorized by this guide.

Open in Designer and double-click route to a human-only
launcher. Configure the optional absolute `designer` executable in the local
toolchain profile; no machine path belongs in the manifest. Zero processes or
one unrecorded file permits a launch request; a repeated recorded file/PID warns
to switch windows and offers a human override (choose No if Designer asks to
discard changes). Two processes or uncertain identity require Copy Path/Show
Folder. PID birth time prevents reuse of an exited process identity. No package
reload/save/close API or bridge/mailbox is used. Policy tests passed; real menu
interaction/screenshot and full slice acceptance still pending. Existing MCP
inspect response returns a proposal only, never a launch.

`inspect_source_art_link` now returns `designer_open_proposal`,
`designer_open_reason`, `designer_pid`, `designer_open_human_only: true` and
`designer_launched: false`. Proposal values are `propose_open`,
`switch_window_or_human_override`, or `copy_path_or_show_folder`. These are
advice for the artist, not permission for an agent to launch Designer by another
route. Native handler/policy and sampled live MCP passed; actual click
acceptance remains pending. Configure `designer` only in the local toolchain
profile alongside cooker/renderer/library paths, not in source manifests.

### Artist creation entry (lab WIP)

Right-click exactly one writable `/Game/<folder>` in the folder tree:
Create Source -> Substance Designer. Enter job name, format and power-of-two
size; Preview shows the separate SBS/manifest/shortcut/work paths and monitoring
warnings without writing. Create applies the same session-owned native plan
service as MCP. Editing fields or closing the form cancels its old plan; it never
deletes source files. Generated files/receipts remain outside Content, except
SBS+manifest under `_Source` and the editor-only shortcut. A generic SD source
icon/thumbnail is registered. Native menu/contract tests passed on create-ui04;
actual visual/click and complete production acceptance remain pending.

Default placement is `next_to_assets`. Source files and their manifests belong in
`Content/<FX folder>/_Source/`. The source shortcut is an editor-only
`UForgeSourceLink` asset beside the FX assets, with just Job ID and a project-relative
manifest hint. Output contracts are not copied into the shortcut. `separate_root`
retains the configurable project-relative `SourceArtRoot` alternative.

Generated artifacts must use `Saved/ForgeSourceArt/<JobID>/`, never Content:
exports, staging, run receipts, caches and backups. Placement preview never
creates these; separate create/export operations use the validated paths.

Manifest discovery scans Content and the configured separate root with explicit
limits (8192 directories, 256 manifests) and does not keep a second index. Existing
paths are canonicalized; reparse-point traversal, outside-project paths, `..`
source paths, unsupported schema, non-texture outputs and formats other than
grayscale8/rgba8 are rejected. One output only. Initial adapters support linear
grayscale/G8 or masks RGBA8, Effects group, mask identifier and explicit-preview
same-asset updates. Unsupported contracts refuse rather than silently overriding.

Resolution uses Job ID, not the manifest hint. Multiple registered shortcuts or
multiple discovered manifests with that ID are `ambiguous_binding` and refused.
Moved shortcuts resolve the original manifest and report `source_not_with_assets`
when the source is no longer in their neighboring `_Source`. Forge does not move
source files, edit redirectors or claim this state is `target_moved`.

`IsEditorOnly()` is implemented on the shortcut. Actual Windows native cook in
the clean UE5.8 lab excluded the shortcut while cooking linked runtime texture
and material, with source hashes unchanged. This is not a packaged-game load
test, other-platform certification or rendered appearance acceptance. Without Forge installed,
the shortcut's native class cannot load; SBS/JSON on disk remain independent files.
Deleting a shortcut must never delete source files. A native test now deletes the
actual saved shortcut package and verifies SBS/manifest hashes unchanged. Registry
removal shows a source-location notice, never deletes source files. Actual human
Content Browser click/toast render and asynchronous registry convergence remain
pending; a registry warning from just-saved/deleted fixtures is retained.

## Read-only API

Use the existing authenticated/session-bound `call_tool` entry point. These are
registered read-only service entry points, not alternatives to existing safety gates.

```json
{"toolset_name":"VFXAssets","tool_name":"preview_source_art_job","arguments":{"asset_folder":"/Game/Effects/Sparks","job_name":"SparkMask"}}
```

```json
{"toolset_name":"VFXAssets","tool_name":"inspect_source_art_link","arguments":{"asset_path":"/Game/Effects/Sparks/SRC_SparkMask.SRC_SparkMask"}}
```

Preview reports current placement, proposed relative manifest/work paths and
Auto Reimport warnings without changing Preferences or creating any file/asset.
Inspect refuses ambiguity and never launches Designer or relocates files.
Live MCP placement preview passed in BlueprintLab, including traversal and
undeclared-argument refusals. Successful persisted-shortcut inspection and the
human-only Designer proposal passed live MCP; neither launched Designer.

## Explicit RGBA compression choice

`outputs[0].compression` defaults to `masks` for `format: rgba8`; existing
manifests and new job templates keep that default. A user-approved opt-in is
`rgba8_uncompressed`, implemented as native `TC_Masks` plus
`CompressionNone=true`. It is rejected for grayscale8. Both modes stay linear.

```json
{"kind":"texture","format":"rgba8","compression":"rgba8_uncompressed","width":256,"height":256,"srgb":false,"generate_mips":true,"creation_target":"/Game/Effects/T_Mask"}
```

Change the editable manifest, export again, preview the import diff, and approve
before applying. The diff exposes any CompressionNone change; stale plans detect
intervening changes to this flag and recovery restores it. No automatic switch
from Masks occurs. Uncompressed base storage is estimated at4bytes/texel, with
approximately another third for a complete mip chain; this is not measured VRAM
or a performance guarantee. Native source-byte checks alone do not certify the
GPU result. The existing Masks render failure remains recorded separately from
the new uncompressed render test. Cooked platforms and actual visual UI still
require their own verification.

## Auto Reimport diagnostics

Placement/create previews resolve Preferences mappings with UE's native
`FAutoReimportDirectoryConfig::ParseSourceDirectoryAndMountPoint`, including
mounted paths and its relative-directory rules. Parent/child overlap with the
source folder is reported as a potential risk; an invalid mapping is explicitly
unresolved. Configured entries do not receive UE's runtime-only empty-mount
fallback. This diagnostic does not enumerate runtime monitors, prove wildcard
exclusions, or certify enabled import factories. It never changes Preferences.
Native tests inject transient settings, not the project's settings object.

The service reads Monitor Content Directories, Auto Create Assets and monitored
directory settings and conservatively warns on matching `_Source` locations.
Suggested exclude patterns: `_Source/*` and `*/_Source/*`. Existing wildcard
coverage must be reviewed by the human; Forge does not silently edit Preferences.
An underscore folder is not a verified Auto Reimport exclusion. The no-auto-created
asset test, including Substance for UE enabled, is pending. No SBSAR belongs under
Content, regardless of plugin availability.

## Still pending

Actual rendered/click human menus, Designer launch integration, real CLI warning
human approval/re-export, full export failure/timeout/concurrency acceptance,
partial-write rollback, complete state classification and package-sidecar backup.
Save/reopen, project relocation, real proxy deletion, folder moves, actual cook and
visible UI acceptance are not certified by current foundation tests. No TechLab deployment.

## Create/export service — new lab candidate

`plan_source_art_job` plans one linear mask job, square power-of-two16..8192,
grayscale8/RGBA8. Tokens are session-owned, single-use and expire after10minutes;
settings/template changes or existing destination refuse apply. `create_source_art_job`
uses that token to create SBS, manifest and saved shortcut without overwriting.
An external Saved receipt records prepared/source/manifest/created or partial failure
and actual created paths. A cross-process project writer lock protects creation.
Both APIs retain the authoring gate and require authenticated request scope.
They never start Designer. Menu wiring exists; actual click acceptance and complete fault injection remain pending.

The shipped native self-contained templates are owned constant mask starters,
not claims of authored VFX art. P1b real-library graphs still pass through the same
resolver/diagnostic gate at export. Generated manifests contain one `kind: texture`
output, explicit dimensions, channel semantics, linear color/compression/mip/group
contract and creation target. Flipbook remains a distinct unsupported output kind.

`export_source_art_job` starts a worker and returns an export job ID immediately;
`poll_source_art_export` is a read-only query of that session's result. One active
export per source job, at most8retained jobs. An export does not replace a previous
result. Native cook/render, full diagnostics, decode and manifest/source rechecks
precede publication. The public PNG is moved from private staging under Saved;
no SBSAR, receipt or image is generated into Content. No texture is imported.
Poll success means the query succeeded: inspect `status`, `published` and failure
fields before treating export as successful. Receipt save failure remains failed
even if a published file exists. Early filesystem failures may have no disk receipt,
which is visible as an empty receipt path and explicit export failure.

Human warning approval UI and application shortcuts exist but still need actual
click/render acceptance. Full import failure/rollback and missing/stale output
state classification are still required for full slice closure.

## Native import service — WIP

Preview resolves a single texture by its native Job ID registry tag, not its old
creation path. A matching destination without that tag is never overwritten.
Receipt verification rechecks current SBS/library/bitmap dependency hashes,
manifest hash, published PNG hash and native PNG decode. Old export receipts
without a published-image digest are explicitly refused: export again.

Plans are session-owned, expire at10minutes and need separate approval. Apply
rechecks source/receipt, binding, texture fingerprint and disk hash before write.
Dirty targets refuse. Updates copy the package into Saved before native same-object
reimport and keep material references. A native filename-only repair is distinct
from pixel reimport; moved target alone never triggers a pixel rebuild. No change
returns unchanged. The importer verifies the native import file path/hash and the
actual source format/dimensions before saving.

Initial native adapter supports simple single-block/layer2D textures; package
sidecars refuse until their backup adapter is accepted. Rollback implementation
passed locked-file save denial with truthful memory/disk recovery reporting;
successful restoration after partial writes is not yet accepted. Partial save
or receipt failure is never a successful apply. New-asset failure may leave an
in-memory dirty object; inspect its explicit failed receipt before cleanup/retry.
No automatic crash recovery or disk transaction atomicity is claimed.

Agent tool `preview_source_art_import` returns diff and a non-approved plan without
writing an asset. Authorized agents may explicitly approve and apply this same
native service through the reviewed-plan MCP tools; see SourceArtAutomation.md.

## Human diagnostic review and clone/recovery notes

Review Export Warnings shows raw cooker/renderer diagnostic blocks from a
rejected receipt. Source/manifest/dependencies and receipt must still match.
Human enters reason/reviewer; optional native_package_uid_v1 normalization is
shown alongside raw text. Exact project rules are stored in
Config/ForgeSourceArtWarnings.json with ID/source/reason/reviewer/UTC. Old config
backup/staged candidate files remain under Saved/ForgeSourceArt/WarningReviews.
Unknown fields/types refuse rewrite. Errors, failed processes and other warnings
remain blocked. Approval does not export/reimport automatically. Synthetic unit
reviews are not human approvals; no MCP warning approval writer exists.

Keep SBS/manifests and authored dependencies in source control; ignore generated
exports/cache and local machine profiles. Choose LFS/locking for actual binary
files rather than assuming every SBS is binary. After clone, configure the local
toolchain and export again; the old native import filename may be unavailable.
Preview/approve Import/Update to bind the new local output. Same pixels require
only explicit filename metadata repair, not pixel reimport. A sampled minimal
project clone at a space/Unicode path passed re-export/update and a second fresh
editor reopen, preserving Job ID/moved target/material/settings and original
project hashes. This does not certify every graph/dependency or another machine.
On failure stop and inspect exact asset/receipt /
backup before restoring; no multi-file disk atomicity/crash recovery is claimed.
Inspect now returns additive `states`, `state_limitations`,
`current_comparison_verified`, `latest_export_receipt` and `target_path`.
It reuses native import preview without creating approval tokens. State compares
current source/receipt/image hashes, full base-source pixel bytes and settings.
`up_to_date` means this technical comparison passed, not art, higher custom mips,
runtime rendering or production readiness. Latest failed/stale/unverifiable
receipt, dirty asset or scan limit returns unknown with a reason. Missing source /
output and moved target are distinct; movement is not a pixel-reimport reason.
Read-only Inspect Source Status in the shortcut menu uses the same service.
Sampled states passed native G8/RGBA and live MCP tests; full limit/fault coverage
is still pending. Windows cook exclusion has sampled acceptance; complete clone/move,
AutoReimport and rendered mask/alpha/gamma/mip/edge acceptance remain pending.

GPU calibration is available as `VFXForge.Rendering.SourceArtImportedMask` with
`-ForgeSourceRenderFixture=Import_<GUID>` on a persisted owned test fixture.
It requires a real RHI and constant G8/BGRA8 source, renders a transient material
at256/32/1 pixels, and compares every linear RGB pixel to the imported source
within2/255. RGBA alpha is tested separately as emissive RGB; opaque render-target
alpha is not misrepresented as material coverage. Previews are saved under
`Saved/ForgeSourceArtRender/<GUID>/`. G8/RGBA calibration passed on UE5.8;
nonconstant mask boundaries, alpha blending, real mip selection and full visual
acceptance are still required. Do not run this test against production assets.

RGBA8 describes source/export channels and bit depth, not lossless GPU storage.
The current `masks` contract uses native TC_Masks, which may select lossy block
compression on the target. A real library-graph lab test retained exact imported
PNG bytes but measured a local RGB render error near30/255; an async-ready
uncompressed diagnostic copy removed that discrepancy. The original quality
test is not marked passed. Always review material RGB/alpha and edges over dark
and bright backgrounds before approving use. Forge must not silently disable
compression to hide this loss. Mip captures alone are not exact filtering proof.

Import preview now exposes additive `render_warnings` and
`render_validation: "not_performed_by_import"` to MCP, the same warning in the
human confirmation dialog and the saved import receipt. RGBA/Masks warns about
platform-dependent lossy RGB/alpha/mip edges; G8 does not receive that warning.
Warnings are separate from the edit diff: they never turn an unchanged texture
into a write/reimport request, change compression or approve an import.

Receipt failure after a texture save is still an import failure, even when Forge
verifies memory and disk restoration. Native G8/RGBA lab tests exercise this
with a real locked receipt after a changed asset save and check exact restored
disk SHA. If the failure receipt itself cannot be saved, the durable receipt can
remain `checkpointed`; use the returned failure, exact backup and actual asset
hash, not that stale receipt alone, to decide recovery. Stop before retrying;
release the underlying lock, inspect state and obtain a fresh preview/approval.
This is not crash-safe journaling or an atomic disk transaction.

If `memory_restored=true` but `disk_restored=false`, the in-memory texture may
look restored while the file still contains the new data. Do not save blindly,
reuse the consumed approval token or assume the durable receipt was updated.
Stop, release the underlying filesystem lock, verify the exact checkpoint backup
and restore the affected package only after reviewing paths/hashes. Both G8/RGBA
native lab tests cover this real post-save refusal and test-owner recovery; no
automatic crash recovery is provided or implied.

## Relocation preview after moving a shortcut

`Preview Source Relocation` is a read-only shortcut action. It resolves the job
by ID, snapshots the manifest/SBS and source-folder dependencies, and displays
one destination path and SHA256 per file beside the shortcut's current folder.
Standard library packages remain in the local toolchain. Ambiguous IDs, dirty
shortcuts, malformed dependencies, paths outside the source folder, overlapping
folders, reparse escapes, shared job folders and existing target files refuse.
No destination directory, approval token, asset edit or source move is created.
It is not an executable move plan: absolute references/other consumers and open
Designer files still require checks before an eventual approved move. A prior
export snapshot becomes stale after relocation; export again explicitly.
The native plan/approval/apply/receipt/recovery path now exists with sampled lab
acceptance. Human menu clicks and the wider failure matrix remain unverified.

Relocation uses the same dependency resolver as export with an extra portability
check: authored project packages must use relative dependency/resource paths or
the configured `sbs://` library alias. Absolute/file-URI references refuse with
`SOURCE_RELOCATION_ABSOLUTE_REFERENCE`; export's existing absolute path support
is unchanged. A source edit invalidates the preview hashes. Relative library
graphs and their adjacent bitmaps are tested separately from starter templates.
Registered job ownership now compares actual resolver snapshots, not folder
proximity: unrelated jobs can share a folder; a job reading any file in the move
list refuses with `SOURCE_RELOCATION_SHARED_DEPENDENCY`, even from another
folder. Unreadable/missing consumers return
`SOURCE_RELOCATION_CONSUMER_UNRESOLVED`, not absence of shared data. Combined
consumer analysis is limited to4096unique files/128MiB; exceeding it refuses
ownership clearance. Consumer manifests/dependencies are snapshotted for later
revalidation. This covers registered manifests only, not arbitrary unregistered
DCC files or external projects. Apply must rerun inventory and check all current
snapshots. Native Apply does that recheck, but Designer open-file state is not
queried: the human must explicitly confirm the source is saved/closed and
undeclared external consumers have been reviewed.

`Move Source Next to Shortcut...` obtains a session-owned ten-minute plan, shows
file paths/hashes/warnings and asks for that confirmation. No/cancel discards the
plan. Yes approves only that plan; Apply rechecks source, consumer inventory and
shortcut, acquires project writer and job export locks, copies SHA-verified
checkpoint files outside Content, then moves without overwriting. Manifest moves
last. On failure, recorded moves are reversed and original hashes verified;
`recovery_verified=false` is not success. Receipt contains exact source/target/
backup paths and operation status. Native tests cover stale source, wrong scope,
unapproved/refused acknowledgement, a real locked-manifest failure after SBS
move with verified rollback, and successful relocation preserving Job ID/hashes.
Source files from the owned test were actually moved; backups remain recoverable.
No multi-file crash atomicity, automatic restart recovery or redirector fix-up
is claimed. Existing export receipts become stale; export explicitly again.
No MCP approval or relocation writer endpoint is exposed.

Agents can call the registered read-only `VFXAssets` tool through `call_tool`:

```json
{"toolset_name":"VFXAssets","tool_name":"preview_source_art_relocation","arguments":{"asset_path":"/Game/Effects/Sparks/SRC_Mask.SRC_Mask"}}
```

The only argument is the exact shortcut object path. The same service used by
the human menu returns source/target/hash/byte-size per file, warnings and the
registered-consumer snapshot count. `approved`, `files_moved`,
`designer_launched` and `external_consumers_verified` remain false. No plan
token is created. Additional arguments such as `approve` are rejected. Failure
codes from the shared resolver/ownership/collision checks are preserved.
The artist must separately approve the move in the menu after reviewing the
source and external consumers. This query does not inspect open Designer files
or certify arbitrary external projects, wildcard safety or visual quality.

The lab render test now independently checks mip2 for G8 and explicitly
uncompressed RGBA: it resolves the active device profile and requires linear
TMGS_SimpleAverage,2x2 kernel,no sharpening or preserved/black border. Expected
mip2 values are 4x4 averages of source mip0, not a copy of GPU/built mip data.
RGB/alpha and boundary pixels are checked after import and update. Unsupported
filter settings fail explicitly. This sampled oracle does not certify all mip
levels, sharpen/coverage/normal filters, other platforms or the retained lossy
Masks case. No production texture settings are changed to satisfy the test.

Native `VFXForge.Persistence.SourceArtLibraryRelocationGray` and `RGBA` exercise
real library graphs and adjacent bitmaps through actual source move, old receipt
refusal, re-export and same-texture update. Every imported byte matches the new
PNG; texture path and in-memory material reference survive. These are technical
pipeline tests, not render quality acceptance or proof of persisted reopen/UI.

Fresh-editor persistence is tested separately with
`VFXForge.Persistence.SourceArtLibraryReopen` and an explicit
`-ForgeSourceLibraryReopenFixture=Library_<GUID>`. It loads the moved shortcut,
original texture and saved material reference, resolves library/bitmap dependencies,
checks Job ID, native import path, settings and current comparison, and requires
clean asset dirty flags. Historical valid receipts may name the old source
location; only the newest unambiguous receipt must match current source. A malformed
receipt, scan-limit violation, latest failed/stale export or tie still reports
unknown. Never erase old receipts to make the state appear current.

The isolated clone runner accepts both Import_GUID and Library_GUID fixtures.
It copies source/bitmap/manifest and native assets, never exports/receipts, and
uses a local toolchain profile in the clone. Before explicit export the job is
unknown, not current. After export, preview/update repairs native import filename
metadata in the same texture without pixel reimport when image content is equal.
Job ID, source ID, material reference and declared compression remain intact.
Project-root relocation does not imply target_moved; actual asset renaming does.
Current data and target_moved can coexist. Separate fresh-editor checks prove
the repair was saved, not only applied in memory. This is sampled technical
portability on one machine, not a license, other-machine or GUI certification.

For `separate_root`, clone the configured authored `SourceArtRoot` as well as
Content (SBS, manifest and authored dependencies). Preserve its project-relative
setting in the destination project. Copying only Content loses the source;
the shortcut hint is not a backup. Do not copy Saved exports/receipts to claim
the job is current. Configure the destination machine's local toolchain profile,
explicitly export again, inspect the import diff and obtain human approval
before updating. Equal pixels can require only native import-filename metadata
repair; that is still an explicit asset update, not an automatic reimport.

