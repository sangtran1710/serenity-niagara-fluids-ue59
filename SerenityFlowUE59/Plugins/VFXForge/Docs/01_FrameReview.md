# Frame Review — UE 5.8.3 editor MVP

Open **Forge → Frame Review**, select exactly one level Niagara actor/component, choose 30/60 FPS, then **Bind selected & Restart**. The panel identifies the bound asset and actor. Move the level camera while held; use Next, Play/Pause, Restart, Go to frame, Capture and End. Close the panel to End. Binding explicitly discards the current particle population.

Frame 0 is reset before the first integration tick. Frame 1 is one simulation step. These are system frames/ages, not individual particle ages or an onset alignment with a reference video. An authored fixed tick delta wins over the 30/60 FPS choice; the actual step and native tick count are displayed. Play performs at most one simulation tick per editor frame and slows down if the editor cannot keep up; it never compensates with a multi-tick burst.

The actual component is used: transform, attachment, instance User Parameters, materials and Data Interface bindings remain in place. ForceSolo is temporarily enabled and automatic component ticking is disabled. The component remains unpaused internally; the shared editor controller advances exactly one native `AdvanceSimulation(1, step)` per editor frame. Pause means no calls to advance. This avoids float-flooring in DesiredAge and keeps editor/world updates between CPU trace steps. Each step is checked against the native tick count; unexpected reset/advance/ownership changes end the session.

The bound perspective viewport uses fixed exposure (panel EV100=0; MCP configurable), motion blur off and selection outline off, so selected particle edges do not cover the artwork. Actor selection stays intact. Each viewport setting (including a previously disabled outline) and the original component active/paused/solo/tick flags are restored on End, close, save, map change, PIE, invalidation or shutdown. Captures record `selection_outline_enabled`. No User Parameter, seed, transform, scalability or authored asset settings are written. **Old particles are not restored.** An originally active completed component may be restarted while restoring playback.

Previous and backward seeks require **Allow approximate restart/replay** before Bind. They reset and simulate forward one tick per editor frame. They are explicitly approximate: world time, moving geometry, asynchronous collision results, external Data Interfaces and nondeterministic emitters are not rewound. No determinism flags are changed. Pause cancels a long seek at the observed frame.

## MCP

`VFXReview.frame_review` is the same controller as the panel. Begin requires the exact `expected_world_package`; `component_path` is recommended (selection is accepted only when exactly one component resolves).

```json
{"action":"begin","component_path":"/Game/Maps/Map.Map:PersistentLevel.NiagaraActor_1.NiagaraComponent0","expected_world_package":"/Game/Maps/Map","fps":60,"manual_exposure_ev100":0,"allow_approximate_replay":false}
```

Use the returned `session_id` for `next`, `previous`, `seek` (integer `frame`), `play`, `pause`, `restart`, `capture`, `end`. `status` needs no session ID. Stale IDs are refused. Other VFXReview tools are blocked during ownership except compile diagnostics; another review sweep/cache cleanup prevents Begin. This is a local ownership protocol, not an authorization boundary. External editor changes still require invalidation checks.

## Capture and support limits

Capture requires Pause, completed seek and the bound active perspective viewport. It draws without advancing simulation, drains rendering commands and reuses Quick Capture's stack gate, PNG/hash/ImageContent and numbered output layout: `Saved/Forge/Effects/<Effect>/Captures/NN_FrameReview/`. `capture.json` adds requested/observed frame, native ticks, step, source revision when available, component context, raw override-byte CRC (not DI/object internals), camera, exposure and show-flag evidence. `file_written` and `effect_visibility` remain separate. Uniform/empty completed frames are allowed.

The CPU spawn marker fixture checks visible frame-zero/frame-one correspondence. **GPU, temporal history, collision fidelity and every material's time dependence are not universally certified**; captures retain `render_correspondence: unverified`. TAA/TSR, material Time and other actors can change while Niagara is held. This freezes one component, not the world. Viewport exposure restoration does not restore temporal history.

Stateful CPU emitters in an editor level are supported initially. GPU/stateless, SimCache, automatic destruction/attachment, custom time dilation, authored/component warmup and externally controlled age modes are refused before playback changes. Review is capped at 18000 ticks and 1/240..1/15 second integration steps. Scalability is preserved; a culled/unready simulation fails explicitly rather than silently changing author settings. Synchronous stepping can still cost a heavy simulation tick; there is no production performance claim.

SimCache rewind, whole-world PIE review, temporal/material freezing, full collision acceptance and GPU marker/readback support are follow-up work. No automatic Lab publishing or artist asset edits are included.

## Paste an image and feedback into an Agent

The panel's **Capture** saves the PNG and places the image on the Windows clipboard (PNG and DIB). Paste into your chat with Ctrl+V. **Copy original image** (under Options & details) copies the last capture again, even if you have since moved the playhead. Clipboard failures do not delete the saved PNG; retry Copy Image. App-specific image-paste support depends on the chat client.

Write the art issue in **Note**, then **Copy Feedback**. Paste the resulting text into the Agent: it includes the captured frame/system age, asset, component, world, image path and SHA256, manifest path and your note. **Paste the image before Copy Feedback**, because text replaces the image clipboard. A file path in feedback does not upload the image to a remote Agent. No message is sent automatically.

The note explicitly belongs to the **last captured frame**, not the current playhead. Notes autosave 0.6 seconds after typing stops; Copy Feedback also writes UTF-8 `feedback.txt` and `feedback.json` beside that PNG. Notes are also saved before another capture and on panel close; a new capture starts a fresh note after saving the old one. A draft entered before the first capture is attached to that first capture. Notes are limited to 8192 UTF-16 characters. Missing/changed captures are refused rather than paired with stale feedback. No authored asset or original capture manifest is modified by notes. MCP capture calls do not change the user's clipboard; clipboard operations are explicit panel actions.

## Bookmarks, annotation and whole-review feedback

**Capture** saves the held frame, adds a thumbnail (up to 12 images), and copies the PNG. There is no separate Mark Frame action. Every bookmark has its own original PNG, captured age/context, Note and normalized annotation coordinates. Select a thumbnail to edit its Note or use **Preview / Annotate** to inspect the stored image. Selecting a thumbnail does not change Niagara. **Go to marked frame** is separate, checks the bound component/asset/world and retains the existing approximate replay guard.

The annotation window supports **Arrow, Box, Ellipse, Undo, Clear**. Drag with the left mouse button. Labels 1..32 are automatic per bookmark; refer to these numbers in the Note. The image is aspect-fitted and letterboxed, with geometry mapped into original-image normalized coordinates, including DPI transforms. Save & Close (or closing the window) saves the vectors and an `annotated.png` sidecar; `frame.png` is never painted over. Copy Annotated Image pastes the derived image.

The working manifest is `Effects/<Effect>/Captures/NN_FrameReviewBook/review.json` and is saved on bookmark/note/annotation changes. **Load Review** reopens it, validating image hashes and context. **New Review** starts another list and keeps previous files. One review is limited to one asset/component; camera/seed/revision metadata stays per entry, so this is not a synchronized multi-view or repeatability certificate.

**Copy Review Sheet** exports a numbered contact sheet and copies that image. Paste it first. Then **Copy Review Feedback** copies all bookmark notes and their exact captured context. These two buttons reuse the same export while the review is unchanged; modifications or changed exported files generate a fresh numbered snapshot. There is no automatic message or Lab publishing.

Complete exports are kept under **`Effects/<Effect>/Reviews/NN_FrameReview/`**, outside Clean Cache's generated `Captures` roots. They include `contact_sheet.png`, `feedback.txt`, `review.json`, and `NN_Frame/{frame.png,annotated.png,capture.json}` for every bookmark, with SHA256 receipts and copied originals. A loaded export starts a new working review instead of modifying that export. Working raw captures/bookmarks remain cache; export before Clean Cache to retain your review. Renumbering/moving an export folder manually is not supported by Load Review's absolute project-local paths; images/text can still be shared independently.

## Simple panel workflow

Capture → paste the image into your chat → write a Note → Copy Feedback → paste the text. Notes save automatically after 0.6 seconds without typing, and before switching images/capturing/closing. A save failure stays visible in status and is retried on the next edit or explicit feedback action. Draft notes attach to the first capture.

Select a captured thumbnail and use Annotate to draw. Review Open/New, Seek frame, Copy sheet, Copy all notes and Copy marked image are inside the collapsed Manage / export images section. Precise Go-to-frame and Copy original image are under Options & details. Playback controls remain available above the feedback area. No manual Save Note button is needed.

## Minimal controls (current)

Seek frame, Open, New, Copy sheet, Copy marked image and the Options & details panel are removed from the UI. Playback is Restart / Play-Pause / Next; approximate Previous is hidden because its opt-in control is removed. Backend/API review and export features remain available for automation.

Click a thumbnail, then Delete selected to remove only that entry from the persisted review. The selected note is saved first, the next image is selected, and deleting the final entry clears the note/capture selection. Original capture files stay on disk. Failed persistence keeps the entry. Annotate and Copy all notes remain beside the image list. Earlier sections describe capabilities of previous panel versions; this section defines the current UI.

## Aligned compact layout (current)

Bind / FPS / End and Restart / Play-Pause / Next use equal-width buttons with matching height and spacing. Capture / Copy feedback share one equal-width row above the Note field. Duplicated panel title, actor-name text, captured-frame heading and persistent clipboard instructions are removed; tooltips retain those instructions. Idle Ready status is hidden; other messages and errors stay visible. Notes still autosave and captured-frame context is available on the note tooltip and in copied feedback.

The image area is hidden while empty. Images have a concise count and highlight the selected thumbnail. Annotate / Delete / Copy all notes share an equal-width row. Delete still removes only the selected review entry and keeps saved PNGs. No playback, capture or asset behavior is changed.

## Annotation window polish (current)

Arrow/Box/Ellipse have matching button sizes and a highlighted active tool. Undo/Clear are grouped separately and disabled without marks. Save & close sits at the right. The image uses a dark padded canvas, aspect fitting is preserved, and the cursor is a crosshair. The short footer shows Drag to draw and the mark count (maximum 32); save failures are shown in the annotation window. The title identifies the captured frame. Minimum window size is 560x360; drawing coordinates and exported annotations are unchanged.

## Playback simplification (current)

The panel no longer exposes the 30/60 FPS picker. Bind uses 60Hz integration unless the system has an authored fixed tick delta. The backend retains explicit 30/60 FPS support for existing automation. Reload and restart both reset to frame0 and pause while keeping the bound session. Next then advances one tick; playback starts only through Play. The VFX Review workspace now exposes Review, Inspect and Validate; its Reference section is removed.
