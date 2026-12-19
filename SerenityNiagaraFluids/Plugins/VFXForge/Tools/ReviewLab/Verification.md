# Review Lab MVP verification

Date: 2026-10-05. Target: standalone local app within Axion1986_VFXTest_58; no Unreal/plugin C++ change or Unreal restart required.

## Automated checks

`npm.cmd run check`: Node syntax checks passed for server and browser module.

`npm.cmd test`: 18/18 Node tests passed, 0 failed/skipped. Coverage includes explicit demo state, app/static route boundaries, loopback write token and cross-origin refusal, disk persistence and reopen, previous-revision history, concurrent same-revision refusal, malformed/null JSON and schema rejection, copied media byte/range/HEAD behavior, unsupported/forged/oversized media rejection, missing-media/duplicate IDs, verification/task gates, normalized regions/timecodes, and dependency cycles. Additional tests cover positive/negative alignment intervals, paired play/pause/drift/end boundaries, entered-FPS stepping, independent playback/disposal and backward-compatible feedback-resolution gates.

Tests use isolated OS temporary directories, not Unreal Content or the working Lab store.

## Browser checks

Playwright CLI drove an isolated browser session against the loopback server.

- Created an effect and layer, including route/source-tool/experiment data.
- Imported generated 640x360, 24 fps, 3-second H.264 QA clip as reference and result through real file pickers.
- Created a layer-linked task in review and a result version.
- Verified visual approval without media is refused; after refusal the form remains editable and a valid unreviewed version can be saved.
- Decoded both MP4s and checked reference=1.00s, offset=0.50s -> result=1.50s.
- Dragged a reference annotation region, saved its 1.00s note, reloaded, and checked normalized width approximately 0.40 plus layer/task/version/timecode persistence.
- Downloaded workspace JSON and imported it with explicit confirmation.
- Clicked a saved note to seek the reference to 1.00s and restore its annotation region.
- Visually inspected desktop 1440px breakdown/review and mobile 390px breakdown/pipeline/review screenshots; page width remained within the viewport. Desktop review was recaptured at scroll position zero to check sidebar placement.

Screenshots and generated fixtures live under `output/playwright/`; CLI snapshots are under `.playwright-cli/` and are ignored for source distribution. QA media is synthetic test imagery, not a user reference or rendered effect. A validation rejection produces an expected HTTP 400 console network entry; this is not an uncaught JavaScript exception.

## Review polish checks

Isolated `QA · Polish` demo cloned the previous synthetic QA fixture, preserving the original demo/study. Browser-tested entered-FPS step (1/24s) and paired playback with +0.50s offset: paused at reference 0.691162s / result 1.191135s. Created a repair task directly from feedback, created a genuinely new v02, imported synthetic result media, verified missing reviewer/evidence refusal with the form retained, then recorded an explicitly synthetic workflow resolution. Task note/version links and resolution persisted after reload; version visual status remained unreviewed. This is application workflow QA, not approval of an effect.

Overlay media-stage bounds match at desktop 1440px; mobile 390px has no document-width overflow. Screenshots: `polish-desktop-review.png`, `polish-desktop-overlay.png`, `polish-mobile-overlay.png` under `output/playwright`. Overlay uses object-fit contain; mismatched aspect ratios/cameras remain the reviewer's responsibility. Region marking remains available on either side in Side by side, not overlay.

## Remaining boundaries

No automatic visual breakdown, AI-provider calls, live Forge bridge, task execution/callback integration, frame-accurate video tooling, multi-user identity authentication, disk quota/garbage collection, cloud deployment, or Unreal visual/performance claims. Browser tests establish the tested local flows, not exhaustive device/codec coverage. This MVP is ready for a bounded user/Antigravity trial.
