# Carrier Validation Checklist

Target asset `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster`.

## Current gate state

| Gate | Status | Required evidence | Current artifact |
|---|---|---|---|
| Compile | PASS | `VFXReview.get_niagara_compile_diagnostics`, zero errors/warnings | `Deliverables/Carrier_Validation/get_niagara_compile_diagnostics.json` |
| Stack/data-interface warnings | FAIL | `Niagara.get_niagara_stack_issues`, zero blocking warnings | `Deliverables/Carrier_Validation/get_niagara_stack_issues.json`, 24 warnings |
| Ownership/unattributed scratch | PASS | `Niagara.inspect_niagara_system`, `unattributed_emitter_paths=[]` | `Deliverables/Carrier_Validation/inspect_niagara_system.json` |
| Fresh 1:1 | FAIL | 1080×1080 deterministic capture with nonzero luma/coverage and edge max 0 | `Fresh_1x1/CaptureManifest.json` is black, coverage 0 |
| Fresh 3:4 | FAIL | 1080×1440 deterministic capture with nonzero luma/coverage and edge max 0 | `Fresh_3x4/CaptureManifest.json` is black, coverage 0 |
| Motion >0.5s | FAIL | at least 31 frames at 1/60 or duration >0.5s, nonzero optical speed | Current captures 12 frames, 0.1833s, speed 0 |
| Slow fade | UNPROVEN | 2–4s capture with per-frame coverage/luma decay and isolated tip close-up | No valid artifact |
| SimCache | UNPROVEN | `begin_niagara_gpu_sim_cache` + poll/read cache, trajectory and lifetime evidence | No valid artifact |
| Standalone 60s / 1080p / ≥60 FPS | UNPROVEN | 60s wall-clock CSV, 1920×1080, mean ≥60 FPS, zero hitches >50ms | No valid artifact |

## Required rerun sequence after a non-black carrier candidate appears

1. Run `VFXReview.get_niagara_compile_diagnostics` and `Niagara.get_niagara_stack_issues`.
2. Run `Niagara.inspect_niagara_system` and verify `unattributed_emitter_paths=[]`, no truncation, and exact emitter/module ownership.
3. Run `Niagara.niagara_deterministic_capture` at 1920×1080, `dt=1/60`, warmup 60, seed 42, at least 60 frames, save frames and manifest.
4. Repeat at 1080×1080 and 1080×1440. Reject if mean luma or active coverage is zero, or if any edge-touch ratio exceeds zero.
5. Run 2–4s capture and inspect isolated tip close-ups. Compute coverage/luma over time. A fade pass requires gradual monotonic decay without a sudden one-frame drop or isolated-dot breakup.
6. Run GPU SimCache capture and poll/read the cache. Record cache manifest, trajectory/lifetime fields and SHA256.
7. Run standalone 60s 1920×1080 benchmark. Record CSV, mean FPS, p95 frame time and count of hitches above 50ms.
8. Only after all gates pass, render side-by-side videos and package deliverables.

All captures must include tool name, resolution, dt, warmup, frame count, duration, seed, edge metric and missing metrics.
