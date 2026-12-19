# Working in VFX Review Lab

This is a local planning and review workspace, not an Unreal command runner. The user can inspect/edit the same work in a browser. No automatic reference-analysis model or background task scheduler is connected.

Layer confidence and task status are self-reported, not certified evidence.
Never treat a layer's `tested` string or nonempty task evidence as proof. Inspect
the actual records/result before relying on them. Captured frame notes record
`frameMediaId`, `sourceMediaId` and time; media existence is validated but the
meaning of the note still needs review.

## First trial

1. Read the README. On this machine the active workspace is `http://127.0.0.1:4319`, data in `Saved/ReviewLabQA_Simplify_20261006` (historical name; contains real user reference). Check GET /api/config before writes. Default fresh installs use 4318 / Saved/ReviewLab; do not start that second workspace to work on the user's current reference.
2. Create a new clearly named trial effect. Do not mutate existing studies or user notes just to prove the app works.
3. Import user-authorized local reference media. Record source/provenance and attach timecoded observations.
4. Separate observations from uncertain implementation hypotheses. Break primary and supporting visual layers down before proposing tools.
5. For each layer, record the route, alternatives, why, adjustable controls, source/output contract, cost/risk, and a small experiment. SD/IlluGen/etc. are text planning fields; no DCC software is launched by the Lab.
6. Add bounded tasks with owner and acceptance criteria. In Công việc, use `Brief cho worker` and copy or download the text before acting. Read the same workspace revision the brief names. Report evidence through `POST /api/workspace` and set status to `review` (`Chờ review`). Do not set visual approval, and do not treat `done` as a human visual pass. The brief is a grounding snapshot; it does not stop an unsupported claim by itself.
7. Import an actual authorized render as a version. Record camera/conditions. Give highest-impact timecoded feedback, then propose the smallest next repair.
8. Link repair tasks with `task.noteId` and output `task.versionId`. Feedback can record `reviewStatus` (open/in_review/resolved), `resolvedVersionId`, `reviewAuthor`, and `reviewEvidence`. Missing fields on old notes mean open. Resolution requires a result version with media, reviewer and evidence; for version-targeted feedback it must be a different version. Do not auto-resolve feedback from task status or auto-approve versions from resolved notes.

Review controls offer paired Play/Pause, entered-FPS time steps and opacity overlay. These are browser-time comparisons, not frame-accurate decoding or verified synchronization. The reference is the paired playback clock; offsets constrain playback to the shared interval.

Do not turn a demo clip, placeholder, compile report or GPU attribute readback into a claimed reviewed VFX render. Do not mark visual approved on behalf of the user merely because your tool call succeeded.

## Local HTTP API

Use the server API, not direct edits to the live JSON file. Browser UI uses the same endpoints.

| Endpoint | Purpose |
| --- | --- |
| GET /api/config | Current data/project paths, upload limit, liveBridge=false, process-local write token |
| GET /api/workspace | Envelope containing revision, updatedAt, and data |
| POST /api/workspace | Submit the complete edited envelope using the revision you read |
| POST /api/media | Raw media bytes; returns media metadata to attach in the workspace |
| GET /api/media/{id} | Read a media file already registered in workspace; video Range supported |

POST requires `X-Review-Token` from this server's config. JSON writes require `Content-Type: application/json`. Media POST requires `X-File-Name` with URL-encoded filename and raw file body. The token changes on server restart; refresh config. It is local CSRF protection, not multi-user authentication. No CORS, remote URL-fetch, arbitrary filesystem endpoint or shell execution is exposed.

For a write, GET fresh workspace -> make a minimal targeted change -> POST with the same revision -> verify readback. HTTP 409 means another writer changed it: read again and deliberately reconcile; do not blindly resend your stale whole snapshot. Workspace, media and count limits are validated. The authoritative field/type/status rules are `lib/model.mjs`; preserve required fields. A failed write must not be reported as completed.

To attach media: upload -> append returned metadata to data.media -> assign its id to effect.referenceMediaId or version.mediaId -> POST workspace. The copy is not served until registered. A failed subsequent save may leave an unattached copy, not a completed import.

## Evidence boundaries

- Task state is manually reported; no live process monitor or automatic agent callback is wired.
- Version technical, visual and performance states are independent, manually recorded claims with reviewer/evidence gates.
- Pipeline confidence is a planning record, not an engine compatibility certificate.
- Media display does not verify licensing, rendering correctness, memory cost or frame-perfect synchronization.
- Forge capture/schema integration is a later milestone; do not call it connected today.

## Frame inspection (Soi frame) — agent workflow

The **Soi frame** tab is the main review surface: frame-exact comparison of PNG sequences, pixel zoom, exposure, channel isolation, clipped-pixel highlight, and region marks. It is model-agnostic: any agent uses the same endpoints.

| Endpoint | Purpose |
| --- | --- |
| POST /api/sequences/import | `{name, folders:[...], fps?}` or `{name, video, startSeconds?, durationSeconds?}`. Copies frames into `<data>/sequences/<id>/`. Paths must resolve inside the project root (or `REVIEW_LAB_IMPORT_ROOTS`). Forge capture folders are timed from `sequence_manifest.json` (`simulation_age`); several folders are merged by time. Plain folders need `fps`. Video needs ffmpeg/ffprobe on PATH or `REVIEW_LAB_FFMPEG`. Returns `{id, width, height, frames:[{file,t}]}`. |
| GET /api/sequences/{id} | Sequence metadata. |
| GET /api/sequences/{id}/{000000}.png | One frame. |
| POST /api/archive | `{revision, effectId, mode:'marked'|'all'}`. Writes `<data>/archives/<stamp>_<name>/` (effect.json with all notes/marks, marked frames, final render sequence or all), removes the effect, then deletes its working frames. Only on the user's request. |

Workspace records (optional on older effects):

- `effect.sequences[]`: `{id, name, role:'reference'|'render', onset, note}`. `onset` is the source time treated as 0 when aligning sequences.
- `effect.marks[]`: `{id, sequenceId, frame, t, region:{x,y,w,h}|null, title (optional short label, e.g. "Fan too narrow"), text, author, status:'open'|'fixed'|'accepted', fixNote, fixedSequenceId, reviewNote, createdAt, updatedAt}`. Region is normalized to the image. `t` is time relative to the sequence onset, so a mark carries to the same moment in later versions.

Repair loop:

1. GET workspace, read open marks (`status:'open'`): frame, region, text, and `reviewNote` if it was reopened. Fetch the frame PNG to see exactly what was marked.
2. Fix in Unreal, capture with the same camera/timing (Forge `capture_vfx_review_sequence`).
3. Import the capture as a new `render` sequence and append it to `effect.sequences` (same onset convention).
4. For each mark you addressed, set `status:'fixed'`, `fixNote` (what changed, which knob), `fixedSequenceId` (the new capture). POST with the revision you read.
5. Never set `accepted`: only the user accepts or reopens. Do not archive unless asked.
