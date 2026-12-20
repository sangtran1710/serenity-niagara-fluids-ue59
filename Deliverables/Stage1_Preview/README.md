# Stage 1 preview · UE 5.9

[Watch V15 portrait](V15_3x4_Preview.mp4) · [Source PNGs](V15_3x4/) · [Capture manifest](V15_3x4/CaptureManifest.json) · [Verification](checks.json) · [Anti review](../ANTI_REVIEW_CURRENT_STATUS_V15.md)

The V15 capture contains 120 consecutive frames at 810 × 1080 and 60 Hz for two seconds after 60 warmup ticks. The first frame matches the original reviewed portrait by SHA-256. All 120 PNGs match the manifest, all 120 frames decode, and the four outside edges stay black in the decoded MP4.

The ring brightens while its overall shape stays largely fixed. The clip does not establish continuous advection, natural fade or 60 FPS standalone performance. The visual verdict remains **FAIL**.

[Historical P25N clip](Stage1_P25N_Proof_Active.mp4) uses the [30 active Stage 1 PNGs](../Stage1_P25N_Proof_Active/) at their original 1920 × 1080, 60 Hz cadence for 0.5 seconds. Its decoded border reaches 11/255. It is separate from the V15 capture.

## Reproduction

- [capture_v15.py](capture_v15.py) uses requests and a running UE 5.9 VFXForge session with the saved V15 color portrait scratch system. It refuses to overwrite the existing frame directory. Use a separate working copy with an empty destination for a new capture.
- [encode_previews.py](encode_previews.py) verifies hashes and tick continuity, encodes both H.264 clips, decodes them with OpenCV and writes checks.json. It needs Python, opencv-python and either FFmpeg on PATH or imageio-ffmpeg. Running it replaces the two MP4s and verification file. No frame duplication, interpolation, speed changes or overlays were used.
