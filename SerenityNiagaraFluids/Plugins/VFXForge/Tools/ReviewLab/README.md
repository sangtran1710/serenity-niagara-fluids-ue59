# VFX Review Lab

Local reference, planning, and review workspace for VFX Forge.

Status: local MVP implemented. Manual planning/review and persistence work without Unreal. The live Forge connection and automatic reference analysis are not implemented.

The UI simplification and design polish milestone is complete within the tested scope: three views, shared spacing/type scale, task briefs, desktop/tablet/mobile layouts and review controls. This does **not** mean live worker tracking, automatic dispatch, reference interpretation or production VFX validation are complete.

## Run

**Current machine:** use `http://127.0.0.1:4319`. The running background instance
stores real user reference data in `Saved/ReviewLabQA_Simplify_20261006`.
The QA name is historical, not a classification of all its content as fixtures.
`Saved/ReviewLab` is a separate older workspace; do not merge or replace either
automatically. Read GET /api/config as the authoritative active data location.
The generic start commands below create/open the default workspace, not this one.

Requires the existing Node.js 22+ installation. No npm dependencies or cloud account are needed.

```powershell
Set-Location 'D:\01_Work_Projects\Axion1986_VFXTest_58\Plugins\VFXForge\Tools\ReviewLab'
npm.cmd start
```

Open `http://127.0.0.1:4318`. Alternatively run `./Start-ReviewLab.ps1 -Port 4318`; Ctrl+C stops the foreground server. If that port is occupied, choose another port with the launcher. Never stop an unrelated process to free a port.

The Lab can also be running in a managed terminal session. Check the URL before launching another instance. Historical hidden-process logs may exist under `Saved/ReviewLab`. Do not launch a second instance against the same data directory. Concurrent browser/API edits within one server are revision-guarded; multiple independent servers are not supported.

### User workspace versus QA preview

| Server | Data folder under project root | Purpose |
| --- | --- | --- |
| Default `4318` | `Saved/ReviewLab` | User workspace |
| Active local `4319` | `Saved/ReviewLabQA_Simplify_20261006` | Real user reference; historical QA folder name |

Changing only the port through `Start-ReviewLab.ps1` does not select a new data folder. The isolated preview uses the project-local helper below, not the normal launcher:

```powershell
Set-Location 'D:\01_Work_Projects\Axion1986_VFXTest_58'
node Saved/ForgeCoordination/review-lab-preview.mjs
```

Do not run this helper when `4319` already has a listener. Original QA/demo entries were fixtures and have been removed from the active workspace; subsequently imported user media is real reference, not an FX execution claim. The helper is a dated local entry point. Login startup/recovery is configured as described below.

### If the page fails

### Persistent background instance (configured on this machine)

Windows Task Scheduler task **VFX Review Lab 4319** runs independently of Codex,
at the current user's login, with no execution time limit. It launches
`Keep-ReviewLabAlive.ps1` with the existing preview helper and Node executable.
The supervisor retries after a server exit (5 seconds); a mutex and occupied-port
check prevent duplicate launches. It never kills another listener. The scheduled
task also retries supervisor failures up to three times. No administrator rights
or stored password are required.

URL: `http://127.0.0.1:4319`. Data remains in
`Saved/ReviewLabQA_Simplify_20261006` (now contains the user's reference).
Closing Codex does not stop the task. Windows shutdown, sign-out or sleep can
make it unavailable; login starts it again. This is not an always-online host.
Login startup is configured, but a real reboot/login has not yet been tested.
Logs: `Saved/ForgeCoordination/review-lab-background.log`.

```powershell
# Start / stop deliberately (stopping does not delete any workspace data).
Start-ScheduledTask -TaskName 'VFX Review Lab 4319'
Stop-ScheduledTask -TaskName 'VFX Review Lab 4319'
# Disable future login startup without deleting the task or data.
Disable-ScheduledTask -TaskName 'VFX Review Lab 4319'
```

If project or Node paths move, update the task action before the next login.

### Connection troubleshooting

- `ERR_CONNECTION_REFUSED`: no reachable server is listening at that URL; check the correct port and start the intended instance. This is different from a failed workspace save.
- Stuck at `Đang mở workspace…`: check the browser Console/Network. An older running server can serve updated `app.js` while returning 404 for a newly registered module such as `/work-brief.mjs`. Stop **only that identified Lab server**, restart with current source and reload; a browser refresh alone does not reload the server's route table.
- `EADDRINUSE`: another listener owns the port. Identify it; do not kill unrelated Node or Unreal processes.
- A missing page is not proof of data loss. Verify/back up the intended data folder before attempting recovery; never reset workspace JSON to fix a connection problem.

## Soi frame (frame inspection)

Default tab. Load PNG sequences (Forge captures, PNG folders, or a reference video via ffmpeg) and compare A (usually reference) with B (a render version), frame by frame:

- Frame-exact stepping (←/→, Shift ±10), playback 1×–0.1×, timeline scrubbing with mark dots.
- Alignment by onset: each sequence has an onset time; A follows B by time since onset (different FPS is fine).
- Modes: side by side (auto left/right or top/bottom), wipe, |A−B| difference (same-size renders), flip A/B (X).
- Wheel zoom to pixel level with nearest-neighbour, shared pan/zoom, pixel readout (RGB, clipped flag).
- Exposure (EV, applied in linear light), channel R/G/B/Alpha/Luma, magenta overlay for clipped pixels (≥254).
- Marks: drag a region (M) or note the whole frame; status Cần sửa → Đã sửa (fix note + render) → Đạt, or Chưa đạt with a review note. Marks show dashed on the same moment of other renders.
- Chốt & lưu trữ: archive the effect (notes, marks, marked frames, final render) and clear it to start the next effect.

Captures are 8-bit PNG: lowering EV cannot recover detail already clipped in the capture. Reference video colour is graded; compare colour relatively. Agent API: see AgentGuide.md.

## Use

### Interface language

The current interface uses Vietnamese consistently: Công việc, Tham chiếu,
Đánh giá and Yêu cầu. Forms, accessibility labels, playback guidance, request
errors and worker-brief labels use the same terminology. Technical data keys
remain unchanged for compatibility. Product names, file formats, paths and
user-authored content are preserved. A–B are explicit timeline markers, not
abbreviated technical terms. Labels for implementation routes are translated
separately from their stored values. The interface-language regression test
guards the former mixed-language playback sentence and core labels.

Three views: **Công việc** (default), **Reference**, **Review**. Công việc shows who is active, what is blocked, what awaits review, and what is planned. Reference holds the brief, layer observation versus hypothesis, and pipeline details. Review compares reference and result. Pipeline is no longer its own page.

`Brief cho worker` copies a plain-text snapshot of the current task. It warns when reference, owner, acceptance, or a dependency is missing. It does not dispatch an agent and does not approve visual quality. A worker reads that brief, then posts evidence with `POST /api/workspace` and sets the task to `review`. See [AgentGuide.md](AgentGuide.md).

1. Create an effect; the supplied Magnetic Core study and QA workspace are explicitly demonstrations, not live work.
2. Import a local reference image/video and record its source. Links are metadata only: the app does not fetch or embed Pinterest/YouTube.
3. Fill the visual brief and layers. Pipeline decisions include route, source tool, editable controls, alternatives, cost/risk, outputs, and a validation experiment.
4. Add tasks with owner, layer, acceptance and status. Công việc shows active work, blockers, review, and planned work. `Có bằng chứng / đã chốt` is a recorded claim, not visual approval. Use `Brief cho worker` to copy the current snapshot. No agent is dispatched automatically.
5. Create a version in Review, import its result media, then compare with reference. Use native independent controls or linked Play/Pause. Reference drives paired playback over the common interval, with result time = reference time + offset and drift correction. Time stepping uses 1/FPS entered by the reviewer (1–240), not detected source FPS or exact decoded frame indices. Overlay puts result over reference with adjustable opacity; switch back to Side by side to select a version or mark regions.
6. Enable region marking and drag over the image/video to add normalized-region feedback. Click a note's timecode to seek and display its region. Notes can be edited.
7. Record technical, visual and performance status separately. Verified statuses require a named reviewer; visual approval needs result media; technical/performance verification needs written evidence, and measured performance needs test conditions. These are manual records, not authenticated identity or automated verification.
8. Use `+ Task sửa` on feedback to create a linked repair task. Attach its output version in the task form. Re-review the feedback on a result version, recording reviewer and evidence before marking resolved. A feedback attached to an original version must point to a different result version to resolve. Closing a task does not close feedback, and resolving feedback does not approve the whole version. Reopen feedback via its review-status field when another correction is needed. Old JSON remains valid; absent feedback review fields mean open.

Supported media: PNG, JPEG, WebP, GIF, MP4 and WebM; 150 MB per file. Playback depends on browser codec support (MP4 H.264 was tested). GIF is treated as an image, not a frame-addressable clip. SVG/HTML uploads are refused. File signature checks are format checks, not malware scanning.

## Data and recovery
### Reference review tools

Reference has a collapsible Brief (preference saved in this browser). Collapsing
it widens the viewer without reloading or seeking the video. The toolbar directly
below media opens a timecoded note, downloads a native-resolution PNG frame, and
enables drag-to-mark region notes using the existing form. Chụp frame PNG opens
a note draft. Saving uploads the full-resolution PNG and records its media id,
source media id and timecode with the note; cancelling uploads nothing.
The note shows a thumbnail linking to the stored PNG. This records pixels seen,
not proof that a visual interpretation or implementation is correct.

For video, set A and B at the current playback time, then enable Loop A–B.
B must be later than A. A/B markers appear on the seek timeline with a highlighted
range; clicking either marker pauses and seeks to that boundary. Play with the
native video control; clear the range with Xóa loop. Loop ranges are per-media
and saved in this browser's local storage, not shared workspace evidence.
Reload restores the selected effect, tab, version and Brief preference. Playback
time is restored within the browser tab using session storage; autoplay is not
restored. Deleted effects/versions fall back to an available selection.
Browser timeupdate/seek timing is approximate, not frame-accurate. Image/GIF
references do not expose A–B controls. No action automatically approves visual
quality or dispatches a worker.


- `Saved/ReviewLab/workspace.json`: current workspace and revision.
- `Saved/ReviewLab/media/`: UUID-named copies of imported media. Originals are not moved or modified.
- `Saved/ReviewLab/history/`: previous JSON revisions, written before each successful replacement. These are not media backups.
- Export JSON contains notes/metadata, not the media bytes. Import needs the matching local media copies and an explicit IMPORT confirmation. Back up the whole data folder for a portable archive.
- A stale edit is refused with HTTP 409. The form keeps its values and offers a deliberate refresh/retry; review overlapping edits before saving. No silent last-writer overwrite.
- Do not edit workspace.json while the server is running. To restore history, stop only this Lab server, retain the current file as a backup, copy the chosen snapshot to workspace.json, and restart.
- Replaced/unattached uploads and history are retained; automatic garbage collection and storage quotas are not implemented. Monitor local disk usage.

## Verify

```powershell
npm.cmd run check
npm.cmd test
```

Browser QA evidence is listed in [Verification.md](Verification.md). Agent/API usage is in [AgentGuide.md](AgentGuide.md).

Latest design-polish QA (2026-10-06): syntax checks and **22/22 automated tests passed**. All three views were rendered and inspected at widths **1440, 768 and 390 px**, plus forms, long worker brief and overlay layout. Work headings have 12 px internal spacing, groups 24 px separation and cards 16 px padding. Typography uses Segoe UI with named roles; overlay media share row geometry. Screenshots are under `output/playwright/design-final-*`; the independent record is `Saved/ForgeCoordination/ReviewLabDesignQA.md` at the project root. These checks cover the tested Chromium/content, not every browser or arbitrary input length. They are web UI evidence, not VFX render-quality evidence.

## Location and boundaries

- Application source: `Plugins/VFXForge/Tools/ReviewLab`.
- Project-owned working data: `Saved/ReviewLab` under the selected project, separate from plugin source and Unreal Content.
- The server binds to loopback only. No cloud service, telemetry, shell-command endpoint, or automatic Unreal asset mutation.
- Keep the existing Unreal plugin, gateway, and in-progress native tests unchanged.
- Opening the Lab does not authorize running a task, saving an asset, or approving visual quality.

## First working version

Project -> Effect -> Layer -> Task -> Version / Review.

1. Reference: import a local image or clip, play and scrub, attach observations to a timecode and normalized image region. Distinguish observations from implementation hypotheses. Preserve source/provenance notes.
2. Breakdown: record the primary action, supporting layers, timing, silhouette, value/color hierarchy, and required versus flexible characteristics. Human approval of a breakdown is separate from approval of a rendered result.
3. Layer plan: identify what must remain adjustable; compare texture, material/function, Niagara, mesh, and baked-source approaches. Record the selected route, alternatives, trade-offs, source application, outputs, and a small validation experiment. A route is a proposal until inspected and tested; do not assume a tool's capabilities from its name.
4. Tasks: track owner, dependency, status, acceptance criteria, blocker, and linked evidence. Agent-reported completion is a claim pending review, not an automatic approval.
5. Review: show reference and local result media side by side, allow independent seek and explicit alignment offsets, save timecoded feedback and version history. Do not pretend unrelated clips have matching frame rates or timing.

## Verification states

Keep these independent and tied to evidence and reviewer identity:

- Technical: compile, save, or functional validation for the stated target.
- Visual: rendered frames/clip reviewed against the approved brief.
- Performance: measured cost under recorded hardware, camera, and test conditions.

Do not infer any of these from a successful tool call. Demonstration data must be labeled as demonstration data, never as a live agent or live editor session.

## Integration sequence

1. Deliver a usable local app with persistent notes/tasks, local media, and an explicit demo workspace; no live bridge writes.
2. Map existing Forge capture/review output contracts after schema inspection. Import evidence with project/session/asset provenance.
3. Add bounded agent handoffs and completion reporting only after manual workflows and persistence are verified. Keep explicit task dispatch and human visual approval.

Reuse the project's available runtime and avoid adding a framework or dependency service without a concrete need. Protect file access with an explicit media/data root, path containment and input validation; do not serve arbitrary machine files or silently overwrite source media.

## Initial acceptance

- Launch locally with a documented command; the editor need not be running.
- Create an effect, layers, route decisions, tasks, and timecoded feedback; reload and verify persistence.
- Open supported local image/video evidence and compare two versions.
- Distinguish demo, agent-reported, and reviewed status throughout the UI.
- Validate functional flows, malformed input/path boundaries, and rendered desktop/narrow layouts.
- Report remaining integration gaps honestly. No Unreal build or production asset change is required for the standalone web milestone.
