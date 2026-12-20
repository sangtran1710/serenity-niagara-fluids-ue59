## Rendered art evidence requirement (lab candidate, 2026-10-20)

For a bounded improvement experiment, also follow [07_HarnessExperiments.md](07_HarnessExperiments.md): pin the brief, preserve/probe baseline, test at most two candidates sequentially, compare actual renders, retain failed attempts, and record the recommendation plus reported user feedback. A recorded recommendation is never art approval. Existing ArtReview/VisualComparison gates remain required for Niagara. The experiment ledger does not automatically execute proposed edits or intercept all completion claims.

For art changes, follow [ArtReviewGate.md](ArtReviewGate.md): capture continuous temporal samples with fixed controls, actually inspect them against the reference, record all seven criteria with frame evidence, and repair observed failures within the agreed scope. Capture success alone leaves art not_reviewed. ready_for_human_review is evidence completeness, not visual approval. This protocol is advisory until explicitly integrated into a publishing/enforcement policy.

# Forge mark-driven review loop — lab WIP

## Aggregate boundary evidence

Native production comparison tested an exactly32Mpixel decoded pair and an
exactly128MiB encoded pair. Pixel remainder rejects before raw decode; excess
encoded pair refuses before read. Encoded oracle uses valid8x6 PNGs with private
ancillary padding, native-decoded pixels checked against original; NOT image
complexity/profiling. Repeated obligations count again. Original chunk-size
warnings retained; <=1MiB chunks produce clean final boundary test. New aggregate
live MCP boundary remains untested; don't use earlier DLL receipts for it.
See REVIEW_AGGREGATE_PIXELS_20261014.md and REVIEW_AGGREGATE_BYTES_20261014.md.

## Controlled scene versus capture locks

Camera/exposure/seed locks do not freeze unrelated animated world backgrounds.
OpenWorld zero-spawn control drift can invalidate a comparison even when the
effect repeat is within tolerance. Keep that failure; do not loosen thresholds or
choose a passing retry as proof. A guarded unattended lab-only transient empty
world fixture now isolates this confound (`ForgeReviewStaticWorld`). Its green
sprite/native D3D12 pass is controlled transport evidence, NOT actual FX art or
representative-scene stability. No production capture world mutation added.
See lab REVIEW_STATIC_WORLD_20261014.md and retained failing/passing logs.

## Decoder boundary evidence

Existing shared PNG decoder tested with actual valid4096x4096 and4097x4096 PNGs,
64MiB/64MiB+1 encoded-file fixtures and small corrupt data. Native + live MCP
comparator distinguish IMAGE_LIMIT_REJECTED from IMAGE_DECODE_FAILED. Exactly
16,777,216pixels allowed, above rejected before raw decode; exactly67,108,864bytes
doesn't exceed size limit but must still be a valid decodable PNG. The exact-byte
fixture is INVALID, not proof of a valid64MiB PNG decode. Threshold/limits unchanged.
Tiny/constant fixture equality is not VFX art; aggregate budgets and fuzz remain.
See lab REVIEW_PNG_BUDGET_20261014.md, including retained fixture sizes/timings.

## Comparison budget boundary verification

Native production gate tested32 real PNG obligations producing all32 records,
33 refusal, one-pixel bottom/right ROI and out-of-image rejection. Live MCP fix
with33 synthetic accepted marks refuses before POST; all marks stay intact.
Candidate must be render, never reference, even with empty accepted set. Actual
encoded bytes are accounted again after decode in case pre-read file size changed.
These tiny fixtures aren't large-byte/pixel or editor-responsiveness qualification.
See lab REVIEW_PRESERVATION_LIMITS_20261014.md. No auto-removing approvals to fit.

## Stale comparison bytes: known write outcome

REVIEW_PRESERVATION_STALE includes mark_id, sequence_id, revision and affected
file detail. Before POST: workspace_written:false, mark_write_status:not_issued.
After exact committed readback: workspace_written:true, mark_write_status:verified.
Both report comparison_bytes_still_current:false, write_outcome_uncertain:false
and no visual approval. The latter is a real saved fixed mark with stale evidence,
NOT a successful review and NOT an unwritten change. Inspect, recapture and let
the reviewer decide; don't automatically retry, reopen or roll back the mark.
Real post-commit file mutation was tested on an owned synthetic MCP workspace;
see lab REVIEW_PRESERVATION_RACE_20261014.md. Other races remain separately open.

## Mandatory accepted-frame comparisons before fixed marks (UE5.8 lab)

mark_review_lab_fix now computes preservation evidence server-side before POST,
not from caller-supplied success/report paths. For EVERY recorded accepted mark,
it resolves the approved baseline and candidate at the exact relative/onset time,
verifies imported hashes and dimensions, matches recorded capture controls and
computes existing display-RGB difference masks in the marked ROI (null=full frame).
Normalized ROI maps to enclosing pixel bounds: floor min, ceil max. Threshold8
is a diagnostic pixel-difference choice, NOT an artistic pass/fail threshold.

Missing/legacy/stale baseline, absent sample, mismatched controls or self-comparison
refuses REVIEW_PRESERVATION_REQUIRED before workspace POST. No disable/bypass flag.
Bounded to32 accepted obligations,128MiB encoded pair bytes and32M decoded pixels
per fix. Exceeding budget refuses explicitly, never drops accepted marks. Plan a
deliberate smaller review scope; don't delete approval evidence to force passage.
No accepted obligations produces an explicit empty set, not an art certificate.

Persisted forgeFixEvidence.accepted_frame_comparisons includes mark identities,
baseline/candidate hashes, requested ages, actual pixel ROI, controls and masks.
all_required_comparisons_computed means coverage/computation, NOT preservation
accepted. art_preserved:false and existing human acceptance status stay distinct.
Artist must inspect A-B; world/RNG/approval authentication remain unverified.
PNG snapshot rechecked immediately before POST and after verified readback. Stale
bytes after write return failure with workspace_written:true/mark_write_status:
verified, no auto-rollback or blind retry. Entire workspace revision CAS remains.

Source checkpoint linkage is still separately explicit; comparison doesn't create
asset backups. Lab UI/API ownership remains separate. Native/sample integration
tests are not actual Spark Burst human acceptance; see lab verification reports.

## Retained imported identity in baseline reads (UE5.8 lab)

Preservation-plan reader now compares decoded baseline PNG to sanitized retained
forgeCapture.frame_identity from a native verified import. Inspect both
baseline_png_verified and baseline_matches_retained_import_identity: the former
is decode/time/dimension binding, not proof of unchanged bytes. A valid replaced
PNG reports baseline_png_changed_since_retained_import and the selected expected
retained_import_sha256. Legacy/unverified identities report explicit missing
evidence, never retroactive success. Page-level hash and decode flags are separate.
The full sequence identity array is not duplicated in each returned row.

These are stored import hashes, NOT authenticated immutable hashes at the user's
acceptance click. Changing both metadata and files could defeat that observation;
approval_provenance_verified/preservation_verified stay false. Do not claim art
preserved until all pages, recorded controls, current source and comparisons are
verified and reviewed. Mandatory fix gate and real pilot remain pending.

## Capture/import byte identity (UE5.8 lab)

New capture registration requires each PNG to match its recorded png_sha256.
Push decodes actual imported copies, compares hashes/dimensions, checks source/
copies before workspace POST and copies after readback. New forgeCapture retains
sanitized frame_identity (ordinal/age/imported basename/SHA), not raw frame paths.
capture_and_import_bytes_verified means those native checks passed, NOT permanent
file locks, human acceptance or art. Pure descriptions: declared_capture_hashes;
legacy missing hashes: legacy_hashes_unavailable, not retroactive certification.

Source changed before import: inspect failed job, don't blindly retry. Failure
after import may leave orphan_sequence_id. Changed copies after verified workspace
write retain workspace_written:true/attachment_status:verified and
imported_bytes_still_match:false. Don't claim nothing was written or auto-delete
evidence. Baseline consumption of hashes and mandatory comparison/fix gates remain
pending; hashes don't certify reviewer authorship, controls/world or preservation.

## Read approved-frame preservation obligations (UE5.8 lab)

Current reader also binds each page to local imported seq.json/PNG under the
verified same-project Saved workspace. Inspect baseline_png_verified and
baseline_binding_issues, not merely timing_and_region_resolved. Exact metadata
time within declared1microsecond tolerance, original index when relevant, safe
GUID/path, actual decode/dimensions/SHA must verify. No nearest sample is chosen.
baseline_png_verified:true means current file bytes, NOT approval-time identity
or art preservation. page_baseline_unresolved is page-local; other pages still
need reading/binding at the same revision. Workspace revision is not rechecked
after local file decoding; receipt states that limitation. Snapshot/import hash
chain and mandatory comparison evidence on fixes remain open.

Use the existing marks reader, not a second review database:

```json
{"toolset_name":"VFXReview","tool_name":"get_review_lab_marks","arguments":{"effect_id":"<effect-id>","include_preservation_plan":true,"candidate_onset_seconds":0,"offset":0,"limit":32}}
```

Poll get_review_lab_job as usual. candidate_onset_seconds is REQUIRED explicitly
when requesting a plan; without the plan it is rejected. Old marks-only calls
remain unchanged. preservation_plan scans ALL recorded accepted marks, independent
of the open/fixed mark output filter. Its obligations and has_more use their own
accepted-record pagination with the same offset/limit. Follow plan.has_more even
when the ordinary marks page is empty; read every page at the SAME revision.
An unrelated new workspace revision means deliberately restart the read.

The baseline is fixedSequenceId when present (the approved fix), otherwise
sequenceId. Original mark.frame is NOT treated as the frame index of a different
render. Lab mark.t is onset-relative: baseline age=t+baseline.onset and candidate
requested age=t+explicit candidate onset. Region stays normalized; null means
full-frame. Convert to pixel ROI only after verifying real image dimensions.
Missing render/onset/time/region or ages outside native capture0..60 produce
unresolved_reasons, not silent omission; global total_unresolved includes rows
outside the current page. Duplicate identities reject the plan.

candidate_ages_on_this_page is a deduplicated sorted schedule proposal, not a
capture result. Collect all obligations, deliberately group at most30 distinct
ages per capture and add explicit context ages if fewer than3; never drop marks
to meet capture limits. Near-equal ages may fail native float conversion; resolve
them explicitly. Changed onset is not automatically proof of comparability.

This is NOT approval verification or the finished ratchet: recorded accepted
status may be synthetic or agent-written elsewhere. approval_provenance_verified
and preservation_verified remain false; baseline_png_verified can be true only
for current decoded-file binding, not approval-time identity. Bind actual approved
PNG/hash/frame time/controls and compare every relevant ROI before any claim or
fix receipt. Forge does not reopen/accept/edit marks or auto-capture from this read.

## Recapture an exact requested schedule (UE5.8 lab)

Existing capture_vfx_review_sequence accepts optional sample_times_seconds,
3..30 strictly increasing numeric ages0..60. Do not send start_seconds,
end_seconds or frame_count alongside it. Use it to preserve irregular approved
sample times; do not substitute a nearest frame or silently drop marks. More
than30 ages require deliberate multiple captures, not truncation. Fewer than3
need an explicit surrounding schedule; Forge does not invent extra ages.

```json
{"toolset_name":"VFXReview","tool_name":"capture_vfx_review_sequence","arguments":{"review_session_id":"<owned-session>","sample_times_seconds":[0.15,0.825,1.45],"manual_exposure_ev100":1,"random_seed_offset":17,"horizontal_fov_degrees":60,"camera_location":{"x":0,"y":-400,"z":0},"look_at_location":{"x":0,"y":0,"z":0},"analysis_id":"<approved-technical-analysis>"}}
```

Camera coordinates are illustrative, not a project preset. Manifest reports
sample_timing_mode:explicit_ages and requested ages; native Niagara seek consumes
float/integration steps, not a measured display clock. Times collapsing to the
same native float refuse. Existing range mode remains unchanged. Locked controls
are necessary but not proof of world/RNG or art comparability. No automatic
accepted-mark resolution or human approval is added by this capture option.

## Pixel measurements in the existing comparison tool

Optional common background + pixel ROI + explicit byte threshold are supported
by compare_niagara_preview_images; no new comparison tool. Legacy full-image
metrics remain full-image and threshold8 even when a new measurement ROI or mask
threshold is supplied. The new masks report selected pixel count, ROI coverage,
bbox (top-left, max-exclusive), pixel-center centroid and weighted RGB code luma.

```json
{"toolset_name":"VFXReview","tool_name":"compare_niagara_preview_images","arguments":{"baseline_path":"<Project>/Saved/VFXForge/Reviews/Baseline/sequence_001.png","candidate_path":"<Project>/Saved/VFXForge/Reviews/Candidate/sequence_001.png","background_path":"<Project>/Saved/VFXForge/Reviews/Control/sequence_001.png","measurement_roi":{"x":300,"y":180,"width":320,"height":220},"mask_difference_threshold_8bit":8,"write_heatmap":true}}
```

Replace `<Project>` with the selected actual absolute project path. ROI must fit
the decoded images; no clipping or rescaling. Background must share dimensions.
All inputs stay under Saved/VFXForge and safe physical paths. Default mask
threshold8 is a pixel-difference choice, not a performance threshold or art brief.

Use `difference_mask` for A-B changed pixels; with background, inspect
`baseline_background_mask` and `candidate_background_mask`. Empty selection
returns0 count/coverage and null bbox/centroid/luma, never a dummy zero-size form.
If fills_entire_roi/touches_roi_border/bounds_may_be_roi_limited, do not infer
unclipped fan width from the box. region_isolated:false always: glow, shadows,
environmental changes and motion can dominate. Do not silently adjust threshold
until a desired answer appears; record the choice and compare stable controls.

PNG bytes/bit depths/hashes are evidence, not a camera/exposure/seed/timing or
gamma/ICC certificate. capture_comparability_verified:false and art_accepted:false
remain explicit. Weighted8-bit RGB luma is not radiometric/linear brightness;
alpha ignored. Physical angles/world area/particle count/frame timing are not
inferred. A pixel width ratio requires an externally justified comparable setup,
non-clipped masks and human interpretation; no automatic art grade is returned.

Native rectangle/decoder/handler contracts17/17 (one existing fault warning),
matching live MCP success/refusals and actual saved D3D12 frames are documented
in REVIEW_IMAGE_MEASUREMENTS_20261014.md. Actual frame masks saturated the ROI;
the tool exposes that limitation rather than claiming an isolated silhouette.
Time-series peak timing, reference alignment and actual Spark Burst acceptance
remain open; no6/7 closure or TechLab deployment.

## Link the saved baseline to a fix receipt

`mark_review_lab_fix` now accepts optional `baseline_checkpoint_id`. Create that
checkpoint deliberately before editing/capturing. Forge reopens its native disk
receipt and verifies backup hash, exact asset and creation time not later than
the candidate capture. Recheck at queue/pre-POST/readback; changed evidence fails
explicitly. No automatic backup, save, rollback or user acceptance is introduced.

```json
{"toolset_name":"VFXReview","tool_name":"mark_review_lab_fix","arguments":{"effect_id":"<effect-id>","mark_id":"<open-mark-id>","push_job_id":"<successful-same-session-push-job>","fix_note":"<actual causal change; awaits human review>","expected_revision":4,"baseline_checkpoint_id":"<earlier-saved-checkpoint-id>","analysis_id":"<approved-analysis-id>"}}
```

Existing calls without the optional field stay compatible; their mark evidence
reports durable_checkpoint_linked:false. With verified evidence the persisted
mark's forgeFixEvidence.baseline_checkpoint contains ID, asset path, baseline
SHA256, UTC and single-saved-package/unloaded-recovery limits. Source fingerprint
remains identity evidence, not a backup. Read it through get_review_lab_marks
with include_reviewed:true; job success does not itself mean art accepted.

This establishes chronology before capture, not proof of artistic improvement
or proof every causal edit occurred after backup. Dirty RAM/external dependencies
are not checkpointed. An invalid baseline after verified write reports that the
mark already persisted; do not blindly retry or alter user accepted marks.

Build review-mark-checkpoint01 exit0,24.6275426s; matching ReviewLab15/15
(14 clean+1 fault-warning test),31.450632s. The package restore regression in
this execution uses an already-restored baseline (idempotent); earlier native
and live-MCP tests prove actual changed-package recovery. New metadata contract
tests wrong asset/unverified/not-ready/late/invalid chronology/hash and legacy
compatibility; no pure JSON fixture is called native disk/MCP acceptance.

Live MCP review-mark-checkpoint-live01.json: BlueprintLab41608 instance
A093062A4BC4D0F41C84FEA2EB656892; isolated Node63548/14318 owns only
Saved/ReviewBridgeCheckpointMarkLive01. Actual saved sprite checkpointF363C9A0419511EF3D09F086AED7A272
created11:36:48Z before candidate capture11:37:27Z. Unused RAM User probe changes
source fingerprint but not appearance; explicit compile/no save first clears
observed pending compilation before checkpoint (creator never auto-compiles).
Real3 PNGs pushed through existing API, revision3->4. Wrong-asset checkpoint
refused before POST; valid checkpoint yields one synthetic fixed mark, revision5.
Second mark stays open, original text/reviewer note retained; never accepted.
MCP marks reader returns persisted baseline ID/SHA and durable_checkpoint_linked:
true. Active PNG viewed: diagnostic green sprite, not Spark Burst repair.

Disk source SHA2562DB9B788A2337C9C68FCCD95F320E5219A53E67D46291321550B2D46DB74C8A2
unchanged. Actor ended through MCP; camera/cleanup receipt returned. Owned Editor/
Node stopped after identity checks, deliberately unsaved fixture probe discarded.
Protected Editors remain. Original Lab server/UI/API not patched; real artwork,
post-POST backup/source race, full fault/session and external-dependency matrix
remain open. DLLA5B1176A20D1A54930364E2B6B387F0449D37C64F5E62D01D464C7F31C7BEF25;
bridge4CC75A7D15F7E707C8F7D691B4E96D4FEC3D81E06940586DC13553E21DB77C74;
testF278765460A941B2B44DAA892DA3791B58BDBD7480B95F371E54A26DD32692D9.
Matching-DLL diagnostic repeated-capture regression1/1 clean,
review-mark-checkpoint-render01,31.9556757s D3D12_SM5. All owned test processes
exited; protected Editor/artist sessions remain. Full suite/art acceptance open.

## Durable package checkpoint via MCP — lab verified scope

After list_sessions/select_session and verifying the project, create an approved
Knowledge analysis. Save the intended source deliberately; never auto-save dirty
RAM to get past the checkpoint guard. The3 tools below now use the native backend.

```json
{"toolset_name":"VFXReview","tool_name":"create_review_asset_checkpoint","arguments":{"system_path":"/Game/Effects/NS_Effect.NS_Effect","analysis_id":"<approved-analysis-id>"}}
```

```json
{"toolset_name":"VFXReview","tool_name":"inspect_review_asset_checkpoint","arguments":{"checkpoint_id":"<32-digit-checkpoint-id>"}}
```

Inspect verifies backup SHA256 and returns asset_path, baseline_sha256,
current_sha256, package_loaded. To restore, use those exact inspected values:

```json
{"toolset_name":"VFXReview","tool_name":"restore_review_asset_checkpoint","arguments":{"checkpoint_id":"<32-digit-checkpoint-id>","expected_asset_path":"/Game/Effects/NS_Effect.NS_Effect","expected_baseline_sha256":"<inspected-baseline-sha256>","expected_current_sha256":"<inspected-current-sha256>","confirm_restore_baseline":true,"analysis_id":"<approved-analysis-id>"}}
```

Loaded package refuses; do not copy a raw backup over it. Arrange an explicitly
authorized owning Editor restart and inspect/recover before opening the asset.
This tool never closes/restarts Editor. Inspect remains available after restart;
write analysis must be freshly valid in the current session. Retain recovery
journal/prior/staging after failure; inspect actual hashes before retrying.
Disk success is not compile/render/dependency acceptance; reload and verify them
separately. Currently one saved Niagara package without sidecars; no dirty-RAM or
external dependency backup. Native14/14 and sampled successful/refused live MCP
evidence are documented in REVIEW_PACKAGE_CHECKPOINT_20261014.md. No menu or
checkpoint-to-mark receipt link yet; old native-only notes below are historical.

Native checkpoint backend now exists for last-saved single Niagara package
bytes, with restart-safe inspection and explicit unloaded-target disk recovery.
It is NOT yet available as menu/MCP tools or attached to mark receipts. See
REVIEW_PACKAGE_CHECKPOINT_20261014.md for exact evidence, retained failures and
remaining gates. No whole-system/dependency, loaded-memory or visual guarantee.

## Source revision changes during mark write

Forge now rechecks the loaded source after a successful workspace readback,
not only before the mark POST. `REVIEW_FIX_ASSET_STALE` retains its code but
distinguishes `mark_write_status:not_issued` from `verified`. In the latter case
`workspace_written:true`, `asset_revision_still_current:false` means the mark
really persisted, but the source changed since its candidate capture. Inspect
that mark and recapture; no automatic rollback, overwrite or retry is performed.
This check reports state at readback, not a permanent source lock.

Malformed/different workspace readback after POST instead reports unknown write
outcome with the existing partial-write receipt and candidate ID. It must not
claim an orphan or pretend the POST never happened.

Native FixSourceRevisionContract creates an actual RAM-only Niagara system,
fingerprints it, changes a typed exposed default, and verifies both prewrite and
post-verified-write receipt semantics. The guard preserves intervening value
and dirty state; missing/empty source evidence fails closed. This does not yet
prove a live HTTP race or MCP source-change injection.
Build review-fix-source01 exit0,31.2619661s; ReviewLab11/11 (10 clean+1 native
disk-fault warning test),30.5946161s D3D12_SM5. DLL
F3DBECDF031C2B79EEFF5CD27BB88272242AA11020336A27C867D722DE0095AF;
bridge EA784E62D63C605EA36E5139F9AB98C0C23D4FA54A6A8F53F526BF1FA83F872D;
test0520E03CC60785FB1AD62310700719B6C716B62130EC7793881A6249563AEF28.
Matching-DLL repeated randomized rendered capture regression1/1 clean,
review-fix-source-render01,33.06373s. Full/ROI normalized RGB MAE by frame
0:0.001536055/0.001231638;1:0.001433366/0.001090626;
2:0.001453082/0.001712068. This does not add live MCP race evidence.

## Rendered repetition fixture —2026-10-14

The opt-in native SpriteSequenceFrames fixture now accepts
`-ForgeReviewRepeatCapture` with `-ForgeReviewCaptureLocks`. It verifies a real
RandomRangeFloat source on Uniform Sprite Size with literal32/96 bounds, keeps
the authored lifetime/color/renderer checks, captures two separate effect review
sessions at EV100=1 and component seed offset17, and compares decoded RGB at
all3 identical sample ages. A zero-spawn control and repeated control still
check background drift and real onset/active/decay occupancy. No tolerance raised.

Build review-repeat-render02 exit0,19.514388s; D3D12_SM5 test1/1 clean,32.1401044s.
First run retained failed static-size readback: the old fixture expected literal64
after the new random-size input. Fixed by checking actual dynamic source and
min/max, not skipping size validation. DLL
E6E3A42727691035575B3565A6E587D71859097CF6FC563E6C449DA46653ECEB;
test8CBB9CE2BCC2E1B1417DA6ED3694569E2B05F438B07FAB8F2013C91486024524.

Normalized RGB MAE full/centralROI by frame:
0:0.001552155/0.001246066;1:0.001448819/0.001099184;
2:0.001468271/0.001722738. Existing tolerance0.011765 is diagnostic, not
an exact-pixel identity guarantee. Effect/control occupancy0.408842/0.408752/
0.001326 proves visible onset/active and disappearance, not two blank images.
Viewed original/repeated active PNGs and original decay PNG: visible green sprite
then empty scene. This fixture is NOT Spark Burst artwork or user art acceptance.

All48 particles remain coincident, so this is a bounded random-size aggregate
render test, not proof of spatial/velocity random populations, changed-seed raster
sensitivity, general cold-start reliability or GPU repeatability. Earlier cold
visibility failure remains open. Captures retained under
Saved/VFXForge/Reviews/E27295D24A8CE196494DBBA2DCA7B408/Sequences/03431AB34755
and F47D57694632D99C343B90AA434C5D1A/Sequences/B51F56C14CD8.
No source packages saved, no Lab UI/server rewrite, no TechLab deployment.

Latest native evidence (2026-10-14): real locked-package save fails explicitly,
restores default bytes in RAM, preserves disk SHA256, retains dirty state for
uncertainty, then an explicit unlock/retry saves. ReviewLab10/10, including one
test with retained native fault warnings. The existing randomized CPU fixture
also proves same component offset17 repeats per-persistent-ID Age/Lifetime;
changing0->17 changes20/20 lifetimes, resetting0 restores baseline. Test1/1.
This is NOT repeatable rendered-video evidence or whole-asset disk restoration.
See REVIEW_RECOVERY_AUDIT_20261014.md for exact source/DLL hashes and timings.

User authorized Forge/MCP packages6–7 work concurrently with package8's pending
human UI acceptance. UE5.8 lab only; no TechLab deployment or Lab UI rewrite.

## First slice: read marks

Use existing ReviewLabPort/ReviewLabDataDirectory settings. Default4318 and
Saved/ReviewLab remain;4319 is refused. Server dataRoot and projectRoot must
match the configured workspace and selected Editor project. Forge only issues
GET requests here; it does not launch the server/browser or write the workspace.
Verify list_sessions/select_session and discover VFXReview before calling:

```json
{"toolset_name":"VFXReview","tool_name":"get_review_lab_marks","arguments":{"effect_id":"<effect-id>","limit":32}}
```

```json
{"toolset_name":"VFXReview","tool_name":"get_review_lab_job","arguments":{"job_id":"<returned-job-id>"}}
```

Poll until succeeded/failed; a successful poll of a failed job is not completion.
Only open marks by default; include_reviewed=true includes fixed/accepted records
for regression review, never grants approval. offset/limit page matching marks.
Compare revision across independently requested pages; restart reading when it
changes. This first slice has no snapshot cursor or automatic reconciliation.
Maximum100/page,2000 marks/effect,1MiB response; larger responses fail explicitly.
Eight session-owned jobs retained. Completed entries expire after ten minutes
without polling and are pruned on a new start. Existing IDs are not replaced.
Five-second timeout per GET. Unknown/legacy missing marks array is treated as
empty; full inspection capability negotiation remains pending.

## Capture push — implemented, sampled live acceptance

`push_review_lab_capture` uses the existing HTTP `/api/sequences/import` and
revision-checked `/api/workspace` contracts; no Lab UI/server changes. Discover
the live schema and satisfy its existing Knowledge gate before writes:

```json
{"toolset_name":"VFXReview","tool_name":"push_review_lab_capture","arguments":{"capture_id":"<capture returned in this MCP session>","effect_id":"<existing Lab effect>","sequence_name":"Candidate capture","expected_revision":3,"analysis_id":"<approved technical analysis>"}}
```

Poll `get_review_lab_job`. A queued receipt is not upload acceptance. Only
session-owned captures registered in this Editor are eligible; arbitrary paths
and receipts supplied by callers are not accepted. Captures expire after ten
minutes; eight retained snapshots maximum. Source PNG canonical paths must be
inside this project's Saved/VFXForge/Reviews, are SHA256-snapshotted (128MiB total,
existing hashing helper64MiB/file). Fixed exposure and seed locks are mandatory.
Capture manifest save failure refuses capture before push registration.

Config/project/workspace match is checked before POST. The full workspace is read
and expected revision compared before importing. One write job at a time; no
silent replacement. Imported frame count and simulation times must match. A render
sequence is attached through compare-and-swap without changing marks, including
accepted marks. Camera/seed/project/engine/source revision metadata is stored as
`forgeCapture` on the sequence, because the current import endpoint only retains
frames/times. Raw frame list is not duplicated into the workspace.

Readback of the committed data/revision is required. Conflict has no automatic
retry. Once import POST is attempted this capture cannot be submitted again,
including uncertain outcomes. Orphan sequence ID is returned when available if
attachment fails after import. No automatic deletion/rollback of Lab evidence;
inspect the job/server state before any repair. Network timeout/malformed/oversize
write response reports uncertainty, never success. Restart loses in-memory jobs/
capture IDs; durable recovery is not implemented. Server restart/capability and
transport failure matrices remain unverified.

Build `review-capture-push03`0 in12.4739709s; matching native ReviewLab suite3/3
with no test warnings in24.4692202s. Tests prove snapshot nonmutation, metadata
retention, marks preservation, stale revision/timing mismatch/duplicate/unlocked
capture/malformed sequence/cap refusals and native no-scope registration refusal.
These native tests alone do NOT prove HTTP import/session registration/readback.
The subsequent live evidence below proves one successful transport path and
sampled refusals; the complete failure-path matrix is still required.
DLL SHA256 `B04EE7F0E358A66C46B6EBB464434D76C451D63607082042A1DD064EEE8BBD2B`.
Bridge cpp SHA256 `862D5C76A190D3D63D6684BFA4436B2168DB20410F28BA148895CC9B68ED9088`.
Bridge test SHA256 `A57EC3F5A5BFBE63E7479B52360454279E246B61B62A1300E96526B832B8EFF6`.
Matching DLL locked sprite capture regression passed1/1 in30.5139605s
(`runtime-extraction-review-capture-push-render03-result.json`). No native MCP
scope was forged: this render fixture correctly cannot register a push snapshot.

### Live MCP capture/push02 evidence (2026-10-14)

New native fixture writer is opt-in (`-ForgeWriteCaptureTransportFixture`) and
requires `.vfxforge-isolated-upgrade`; reuses the tested sprite authoring helper,
saves a fresh GUID package via UPackage::SavePackage and records its path. No
pre-existing fixture was modified. Builds01/02 failed due to TSharedRef misuse;
corrected Serialize argument, build03 passed in19.6861987s. Fixture creation
passed1/1 with no test warnings in26.9882381s. Retained files:
`Content/VFXForge/Tests/SpriteReview_C6391DEB405EFC413BA561AF2CF9F7EA/NS_CaptureTransport.uasset`
and `Saved/ReviewBridgePushLive01/fixture.json`; not production assets.

Matching DLL SHA256 `1BB6BD213D097983B1AB69D33F1D1F1BF014949F5F81B32943AAD896E55F2ABF`.
Verified BlueprintLab PID27724/server32F23A414F099AF96032059D985FBF56, engine5.8.3.
An isolated copy of the existing Lab server ran on14318 with a new blank workspace
at Saved/ReviewBridgePushLive01. No TechLab/server UI files or4319 data modified.
Knowledge gate used a technical hypothesis; not human visual approval.

Live MCP began owned transient review, received native warmup refusal, then
captured three actual911x550 PNGs at0.15/0.825/1.5 with EV1001, offset17,
authored seed12345. Sprite visible in inspected middle PNG. CPU sampled counts
48/48/empty, but particles are coincident at origin: this is not random-cohort
repeatability evidence. Capture registered same-session snapshot successfully.

Push job269085024EB45CABFF5F27B4BBA3F65C completed succeeded: sequence
b44f67b1-41a3-4091-99a6-bf6f9b64d0b8, revision1->2. Native bridge readback passed;
independent disk inspection confirms camera/time/seed/source revision in
forgeCapture and the three exact times/dimensions in seq.json. SHA256 of all
three imported PNGs matches its source. Asset disk hash before/after unchanged:
`2DB9B788A2337C9C68FCCD95F320E5219A53E67D46291321550B2D46DB74C8A2`.

Duplicate submit returns REVIEW_CAPTURE_ALREADY_SUBMITTED. A second real capture
with stale expected revision produces a failed job REVIEW_REVISION_CONFLICT before
POST; unlocked real capture returns REVIEW_CAPTURE_UNLOCKED. Disk still revision2,
one sequence, zero marks; no fabricated approval. end_vfx_review_session reports
camera restored/actor destroyed. Only owned Editor27724 and node66540 were stopped.
Evidence: `review-capture-push-live02.json`, matching Editor/server logs, native
build/fixture result JSON. Full HTTP failures, session/expiry/restart, changed PNG
and partial-write cases remain open. No package6/7 completion or deployment.
Matching DLL native ReviewLab regression also passed3/3 without test warnings in
24.0265608s (`runtime-extraction-review-capture-transport-contract03-result.json`).

## Open-to-fixed writer — sampled technical acceptance

`mark_review_lab_fix` requires effect_id, mark_id, push_job_id, fix_note,
expected_revision and the existing Knowledge analysis_id gate. It uses only a
successful same-session capture-push job for this effect, never an arbitrary
sequence/path supplied by callers. One shared write job slot, eight retained
jobs, ten-minute expiry and existing config/project validation remain.

```json
{"toolset_name":"VFXReview","tool_name":"mark_review_lab_fix","arguments":{"effect_id":"<effect>","mark_id":"<open mark>","push_job_id":"<successful push job>","fix_note":"Describe the causal change and what still needs review.","expected_revision":4,"analysis_id":"<approved analysis>"}}
```

Forge checks the loaded system source revision against the candidate capture
before queue and immediately before POST; it does not load/compile/save/reorder
the source. Missing/changed loaded source refuses. Candidate must be a different
render sequence from the marked baseline, with matching asset/revision and
exposure/seed lock evidence. Only open -> fixed is allowed; fixed/accepted/missing/
ambiguous marks refuse. No accepted/reopen/archive argument exists. Observation,
author, region and reviewer note remain untouched. Existing workspace CAS and
whole-data readback prove only the technical write, not a visual repair.
forgeFixEvidence retains asset path/source revision/candidate with
visual_approval_granted=false. This hash is not an asset backup or restoration
checkpoint. Loaded-object revision may differ after hydration/reopen even while
the disk package SHA256 stays identical; no cross-reopen stability claimed.

Build01 passed in26.0259575s; native suite4/4 without test warnings in23.9159012s.
DLL `CDB67B16E2C5134C9673EEA953AD65F2144FA7563B68227ED3FC93D48C120A31`.
Live MCP selected BlueprintLab1448/DA1051FC4A0B415C0463488213293E4B and isolated
server14318 with Saved/ReviewBridgeMarkLive01. Seeded two synthetic open marks,
explicitly NOT user feedback. Captured/pushed a new diagnostic candidate:
revision3->4, then fixed one synthetic mark through MCP: revision4->5. Exact
fix_note states NO artwork changed and NO human approval. Independent disk
inspection confirms states fixed/open, original notes intact, two sequences.
Repeat fixed-mark job fails REVIEW_MARK_NOT_OPEN, stale second-mark job fails
REVIEW_REVISION_CONFLICT, undeclared accepted:true fails INVALID_ARGUMENT.
Source package SHA256 stays `2DB9B788A2337C9C68FCCD95F320E5219A53E67D46291321550B2D46DB74C8A2`.
Native tests also cover accepted preservation, missing/duplicate mark, baseline
reuse, asset revision mismatch and caller snapshot nonmutation.
Evidence: `review-mark-fixed-live01.json`, matching Editor/server/native logs.
Ended owned review and stopped only Editor1448/node62780; protected Editors stay.

Build02 changes only shared refusal wording and failure-receipt sequence label:
mark update refers to existing sequence_id, not a newly orphaned import. Passed
in14.2574949s; DLL `CE844CD3AB4966C9C4EDF4E0B9E9348D055542C3FC4E7FE47739790E47FBCF69`,
bridge cpp `131DD4AAA92A086D748F77C608A0731AD9D238E2DC00C4C5E2B63AF81314762C`.
Live01 is evidence for its recorded DLL, not blanket certification of build02.
Matching build02 native suite passed4/4 without test warnings in23.9493234s
(`runtime-extraction-review-mark-fixed02-result.json`).

## Partial HTTP writes: reproduced defect and verified correction

Owned `RunFaultServer.mjs` wraps an isolated copy of the existing Lab handler,
without modifying its source/UI: first workspace POST returns409 after real
sequence import; second workspace POST persists normally but destroys the response.
Requests originate from live Forge/MCP, not shell localhost API calls.

On prior mark02 DLL, known409 correctly retained one orphan at workspace revision1.
Response-loss case actually persisted revision2/one attached sequence but labeled
that sequence orphan despite write_outcome_uncertain=true. This is retained as
a failed receipt semantic in `review-partial-write-live01.json`, not waived.
No automatic retries occurred (exactly two import POSTs/two workspace POSTs).

Correction adds one shared failure-receipt annotator. Confirmed refusal reports
attachment_status=refused and orphan_sequence_id when known. Lost response,
server failure, invalid/oversize response or failed post-write readback reports
unknown, retaining imported_sequence_id rather than claiming an orphan. Mark
updates retain existing sequence_id and mark_write_status. Error codes/success=false
remain unchanged. Import already attempted still refuses resubmission; missing
identity is not invented. No automatic deletion or asset/HTTP rollback occurs.

Build01 caught local ImportedId shadowing (C4456); renamed local. Build02 passed
in11.6311109s. Matching native suite5/5 without test warnings in24.4046429s.
DLL `4586677D5D73BEDC7487846A2D15F028DB409E14832DFA311B2F020D05041A1D`.
Bridge cpp `FB78A4D7B68E72955824BD4F9A9DF0A8E30D62A6C898AFA24B20F2E1A212EBA1`.
Bridge test `6C1E24FA4EC8D8642C845A1EDE25020D9EE977D0E3C1A1AD16E11D950C7CAAB6`.

Live retest selected BlueprintLab54568/95DDE92B49585877FE2FFE9FE9DB4FE1 and new
Saved/ReviewBridgeFaultLive02 server14318. First job: REVIEW_REVISION_CONFLICT,
attachment_status=refused, one real orphan, no workspace write. Second job:
REVIEW_HTTP_FAILED, write_outcome_uncertain=true, attachment_status=unknown,
imported_sequence_id c2557af9-4e33-49db-9a7c-c51c09eb436f, no orphan label.
Independent disk inspection: revision2, one attached, two imported; identity matches
the attached record. Retry refuses REVIEW_CAPTURE_ALREADY_SUBMITTED. HTTP counters
remain two import/two workspace POSTs. Source package hash unchanged:
`2DB9B788A2337C9C68FCCD95F320E5219A53E67D46291321550B2D46DB74C8A2`.
Evidence: `review-partial-write-live02.json`, matching Editor/server logs and
native build/test results. Both old/new fault workspaces and their one orphan
each are intentionally retained as lab evidence; no production cleanup/deploy.
Ended review, restored camera, stopped owned Editor54568/node66484 only.

These two fault cases do not complete the full HTTP/crash/session/expiry/source
change matrix. Durable recovery receipts/job restartability and asset restoration
remain open, as do random-particle repeatability and real art acceptance. A failed
job with unknown write outcome must be reconciled with Lab state before any retry.

## Job ownership/expiry correction — native and live TTL verified

Code review found poll renewing Touched before checking expiry: a completed token
older than600 seconds could be revived unless a later create call pruned it.
Poll now checks authenticated owner scope and expiry BEFORE renewal. At/after600
seconds without activity, completed jobs refuse REVIEW_JOB_EXPIRED and are removed;
repeat becomes REVIEW_JOB_UNKNOWN. Wrong/empty session cannot renew/remove another
owner's job. Mark writer uses the same access predicate before consuming push jobs.
Create-path pruning uses the same600-second boundary. Pending work is not silently
deleted by this completed-job policy; native HTTP timeouts remain separate.

Build review-job-access01 passed in23.2028883s; native suite6/6 without test warnings
in24.439061s. Tests cover exact boundary, late poll, valid renewal, unauthenticated/
other client/other server generation, pending vs completed, invalid clock ordering.
DLL `7E11D28566B02B23B3BA7F2579B12C59655FDD7051460E786A2F5774A02892B2`;
bridge cpp `FD276639AEF51B2EC90EC04D2A08EAFA7A7F946F44AC732696330CA1F8FA2EEB`.
These native scope/time inputs are fixtures, not live transport/session evidence.

Live BlueprintLab48168/D336DA7E4CE8C61C478B43AEE76BB38D with owned server14318
created eight independent read jobs and retrieved each result; ninth correctly
refused REVIEW_JOB_LIMIT, no replacement. No workspace/source writes. Actual
ten-minute expiry is running unchanged TTL/clock, not yet accepted. Last poll upper
bound09:41:10 UTC; do not poll target again until09:51:20 UTC. See lab root
OPEN_REAL_TIME_EXPIRY.md and review-job-retention-live01-start.json for live-handle
revalidation and exact token. Protected Editors unchanged. Live wrong-session,
restart/source-change/HTTP matrix and full package acceptance remain open.

Real expiry follow-up: same BlueprintLab48168/server generation verified at
09:51:37 UTC. Target EE3541FE40E673C5D20FC5AE0A28710C returned REVIEW_JOB_EXPIRED,
then REVIEW_JOB_UNKNOWN. No intervening target poll, create/prune, clock/TTL change
or Editor restart occurred. Initial/final second-resolution clock markers differ
by627 seconds; exact monotonic boundary was enforced by native code. A fresh read
job D9F879664B5DAF21EC54348E89027708 then succeeded: expired slots are reclaimed,
not silently replacing valid jobs. Workspace hash before/after identical:
510F1393CAF9FE2797F3F07A34D8BED9941406018E055E786654BECE3C6FF1F7.
Evidence:review-job-retention-live01-finish.json and existing logs. Owned Editor/
node were stopped afterwards; protected Editors unaffected. This closes only the
sampled real completed-job expiry/cap/reclamation case, not the full session matrix.

Read-only recovery audit found ignored rollback return values and unconditional
dirty-flag reset/rollback claims in commit_niagara_preview_tuning. Exact source
evidence and proposed tests are in lab root REVIEW_RECOVERY_AUDIT_20261014.md;
not implemented or accepted yet. Random capture fixture also needs real varying
particle data rather than coincident sprite population. Neither gap is waived.

## Preview default rollback correction — native backend tested, integration open

commit_niagara_preview_tuning now snapshots every requested supported default
before the first write. Uses the existing codec and user-default writer, not a
parallel graph writer. Missing, duplicate, unsupported or non-roundtripping values
refuse preflight. The in-memory checkpoint is private to this operation, not a new
public durable checkpoint feature.

On write/save failure it attempts all existing targets in reverse, retains each
writer receipt, verifies actual typed bytes after each operation and again after
all operations. Later writes corrupting earlier recovered values are detected.
Wrong system/path does not dirty another target. Dirty flag is restored only when
memory recovery is verified; failed/uncertain disk save remains dirty even when
memory recovered. Existing COMMIT_FAILED/SAVE_FAILED codes stay, with
rollback_succeeded plus detailed recovery. No unconditional restoration text.
rollback_guarantee is now false, with explicit supported-default-store scope;
disk_restoration_verified/full_asset_state_restored remain false. No asset save
backup or disk atomicity is claimed by a transaction or successful byte comparison.

Build05 succeeded in17.1336214s, DLL
`C6274F10C022611C1DF4B87964A95F89AB5A7E446D49C74CDB4985A318E146E2`.
Review cpp `E02ECC8A4160A68BC91E05294F933009B4494A00ED182E1B5DAA65E4137B5643`;
recovery header `CF57B76AEB50FE79D3758307C7A31B0B28564B75AAC65D81A5D770D05795CBE3`;
recovery tests `B016490470A16B4F1D1B90AE207F9D720EB8582AF18272DA250DEE3027FBFBEB`.
Build04 matching native suite8/8 passed in24.4451528s; final05 suite result is
recorded in runtime-extraction-review-default-recovery05-result.json.
Final05 suite passed8/8 without test warnings in23.984097s on that same DLL.

Contract fixture uses actual native stores with injected writer failure/false
success/missing target/wrong identity/later corruption/disk-uncertainty cases.
Separate DefaultRecoveryNativeWriter creates one RAM-only factory system, uses
production SetUserParameterDefault to change float3.5->99, then production writer
and real compile to restore3.5. Clean flag/restored bytes/no pending compile prove
this backend path. No production asset/map or on-disk package is written by these
fixtures. They do NOT prove the full preview commit UI/MCP flow, all types, real
compile/save failure injection, partial disk writes or durable asset recovery.
These remain required before claiming package6/7 complete.

### Native full commit-handler integration (not live MCP/UI)

Automation-only fixture setup/injection hooks are not registered as tools and
do not fabricate authenticated scope or human approval. Fixture calls the actual
commit handler with two RAM defaults and a transient component. Production
SetUserParameterDefault and real Niagara compilation run normally; selected write,
restore and save-branch failures are injected for test control.

Session resolution now checks component asset==stored System and exact system path.
Changed component asset refuses STALE_TUNING_SESSION before any source writes.
PreviewCommitRecoveryIntegration proves: second-write failure after actual first
write; original defaults/clean state recovered; restoration failure reports false
and stays dirty with partial values; injected save failure restores memory but
keeps dirty/disk-unverified; normal commit works; changed component asset refuses.
Save failure is injected BEFORE save I/O, not real lock/partial-write evidence.

Build review-commit-integration01 passed31.5667374s; matching native suite9/9,
zero test warnings,25.4119244s (D3D12_SM5).
DLL `2871EFDFAFAAB2EFE285DBD9C9845F89025BB056A285EA2DFBAB57A2F31876C8`;
review cpp `2939C5BD6CD8754285333ECDAC4D31948688599F0D506FFC7A237C3E57CA9EAF`;
review header `ABF25544215B9F8CA0A1BF5399DAE834C71AEC6D04D1D22FACE4AAAE15D997F2`;
recovery tests `2C1079E7411FA1688BB241681A0D6AF0C860F32DA8D4BFA6EE1F5EF33D1EF868`.
Evidence:build-review-commit-integration01-result.json,
runtime-extraction-review-commit-integration01-result.json, matching logs/report.
No persisted test asset/map writes or production deployment. Full live MCP/UI
resolution, real compile/save failure, all types and durable recovery remain open.
This native handler evidence does not close package6/7 or certify visual repair.
Remaining: source changes between queued stages, server/HTTP partial-write/crash,
session/expiry/restart matrix, durable asset restoration, repeated-random capture,
metrics and actual user-accepted Spark Burst repair pilot. No package6/7 closure.
Owned server snapshot/source/workspace hashes remain unchanged. The older initial
missing-sprite result remains open; later rendered passes are not cold reliability
certification. Mark-fixed writer, visual metrics, repeatable random-particle
fixture, full transport failure tests and user-accepted Spark Burst pilot remain.

## Evidence and remaining scope

Build04 and parser/registry unit1/1 pass. Live MCP against an isolated snapshot
of the existing Lab server reads synthetic fixture marks, retains results and
refuses extra approve fields/invalid page arguments. No real VFX or human review
is represented by that fixture. Production Lab files/workspaces were not edited.

Still pending: full exposure/seed repeatability acceptance; actual capture metadata/import through the
existing sequences API; mark-fixed writer with capture+asset checkpoint/hash;
complete HTTP failure/restart/job expiry/session isolation/regression matrix;
Spark Burst v3 repair pilot and human acceptance; UE5.3 verification.
Never set accepted or archive for the user. Forge owns asset restoration; Lab
evidence is not a checkpoint backup. No full6–7 completion claimed.

## Capture locks: partial technical implementation

`capture_vfx_review_sequence` retains its required/legacy arguments and adds
optional `manual_exposure_ev100` (finite -16..32) and `random_seed_offset`
(signed int32). Native viewport exposure and component offset are scoped and
restored on return, including warmup/error paths. Seed requests require enabled
stateful emitters with authored determinism; unsupported cases return
`SEED_LOCK_UNSUPPORTED` without changing source flags. A nondeterministic
transient-copy adapter is not implemented. Do not change an artist asset just
to make capture pass this guard.

Receipts/manifests distinguish fixed exposure, component offset, authored
emitter/version/seed evidence and DesiredAge integration. They explicitly set
`repeatability_verified:false`: external inputs, time dependencies and repeated
particle/pixel equivalence are not audited by this operation.

Build `review-capture-locks04` succeeded in31.2441204s (UE5.8.3).
DLL SHA256: `90AC2F2C0A92EFFA9AC552871668D2009134C2EBBD37325C113F65E4DBDA283E`.
First build01 failed due to an incomplete derived viewport type and test
constructor; fixed using the native base viewport with its explicit constructor.
Contract tests on build03 passed2/2, including valid deterministic emitter,
nondeterministic refusal, seed preservation and scoped exposure/offset restore.
Matching build04 contract rerun also passed2/2 with no test warnings in24.4060602s
(`runtime-extraction-review-capture-contract04-result.json`).

The D3D12_SM5 `SpriteSequenceFrames` opt-in run uses
`-ForgeReviewCaptureLocks`, EV100=1, offset17. Initial render04 failed occupancy:
no visible sprite (onset/active approx0.00053). Legacy04 passed1/1 in31.0577277s;
the unchanged locked warm04 run subsequently passed1/1 in30.5640704s, with
onset0.286473, active0.286348, decay0.001415. Both initial failure and later pass
are retained; cold/readiness behavior remains unresolved, not waived. Actual
PNG from warm04 was inspected and shows the fixture sprite. This is a diagnostic
fixture, not Spark Burst art acceptance or repeated random-particle proof.

Evidence at lab root: `build-review-capture-locks04-result.json`,
`runtime-extraction-review-capture-render04-result.json`,
`runtime-extraction-review-capture-legacy04-result.json`,
`runtime-extraction-review-capture-render-warm04-result.json` and matching logs.
New capture-lock arguments have not yet been accepted through live MCP on this
DLL. No TechLab deployment, artist session changes or human approval occurred.

## Capture provenance follow-up

Capture now reuses the bounded Niagara validator source fingerprint before and
after the sequence. Unavailable fingerprint refuses before sequence creation;
changed/unavailable end revision returns `CAPTURE_SOURCE_CHANGED`, retaining
frames with their directory explicitly reported but not a successful manifest.
No limit is raised, shader compile requested, or source saved by this check.
Successful manifests include system path, project directory, engine version,
UTC capture time, source revision/unchanged flag and source package dirty state.
This is source identity, not an on-disk backup or a rollback checkpoint.

`review-capture-provenance01` build succeeded in19.5808376s; matching locked
D3D12_SM5 fixture passed1/1 in32.0547784s, with explicit provenance assertions.
DLL SHA256: `4918120B7072763DFEEB9AE815C9727A71F5A90D3938F72F7783832E8B73AE1F`.
Review cpp SHA256: `646E6527C6760166C516327A3E080A2E4E6567538FE5A4F89F44B77FCA8859FF`.
Capture test SHA256: `437AEE95C1472D480359CB4938155143FE6E2CCD1313F3A9C036BC6FF7D3B907`.
The previous initial visibility failure remains unresolved; later passes are not
proof of cold-start reliability. Changed-source/refused fingerprint failure
injection and successful live capture are still pending. No6–7 closure.

Live MCP follow-up on the matching provenance DLL: selected BlueprintLab PID3700
and verified project/server identity. Discovery exposes both optional lock fields.
Knowledge technical analysis was created/read/approved for refusal tests only
(not human art approval). Fractional/overflow seed, EV33 and undeclared random_seed
all return INVALID_ARGUMENT; valid EV1/seed17 proceeds to SESSION_NOT_FOUND for
the deliberately nonexistent review session. No review actor/capture was created.
Evidence: `review-capture-provenance-live01.json` and its Editor log. Only the
owned verification Editor was stopped; protected UI51904 and TechLab63248 remain.
# Capture metadata gate (UE5.8 lab)

For comparisons of Forge captures, set require_capture_controls_match:true on
compare_niagara_preview_images. New sequence frames include png_sha256. Comparator
binds each decoded image to its sibling manifest before comparing recorded
camera/look-at/FOV, exposure, seed offset, frame age and integration step.
Missing/stale/hashless metadata or mismatches return CAPTURE_CONTROLS_MISMATCH
with specific fields/binding errors; no report is written in strict mode.
Default false keeps plain-PNG comparisons compatible, without certifying them.

Example optional arguments alongside required baseline_path/candidate_path:
`"require_capture_controls_match":true,"write_heatmap":false`.
Background, if supplied, must also match recorded controls. Matching metadata is
not proof of world/environment or RNG population repeatability, radiometric
brightness, physical silhouette or human art acceptance. Do not patch old
manifests to manufacture evidence. See lab REVIEW_CAPTURE_CONTEXT_20261014.md.

