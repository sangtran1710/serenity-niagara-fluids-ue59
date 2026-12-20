# Executor B Validation Execution — 2026-12-20

## Scope
Read-only validation of Executor A scratch candidate `NS_P25N_OrganicCurlScratch`. No master asset mutation, commit, or push was performed.

## Evidence
Raw MCP responses, extracted JSON, manifest summary, fresh 1:1 capture, and SHA-256 index are in this folder.

- `scratch_manifest_summary.json` SHA-256 `250700b45d7029db28027f3c7a2645c6f4beb810613611cb4542175ba78ccf35`
- `fresh_1to1/CaptureManifest.json` SHA-256 `7f5430a374e5e8429c5fb575bc16a236d6a9692678a0e0d9c674185fb5aa7180`
- `inspect_niagara_system.raw.json` SHA-256 `aa81711a8215369a710b1989ee09c62f404b506bb60cb30ceed63d6983551878`
- `probe_niagara_simcache.raw.json` SHA-256 `46112b3e477d32a89d3142999af7430f81721a6ddfa7dac4b045cec839ad7bd6`

## Gate matrix

| Gate | Result | Evidence and interpretation |
|---|---|---|
| Compile diagnostics | **PASS** | `get_niagara_compile_diagnostics` reports `compile_healthy=true`, `outstanding_compilation=false`, 0 errors, 0 warnings. This is compile evidence only. |
| Niagara stack issues | **PASS** | `get_niagara_stack_issues` reports complete read-only inspection with `issue_count=0`, `warning_count=0`, `error_count=0`. |
| Post-restart scratch inventory | **PASS** | `inspect_niagara_system` reports 1 handle, 1 returned emitter, 2 owned emitter objects, 1 handle-instance emitter, no truncation, `unattributed_emitter_paths=[]`, and 0 exposed User parameters. |
| Fresh 1:1 capture | **PASS (technical capture)** | 1080x1080, 60 frames, dt 1/60, warmup 120, 0.9833 s, all assets resident, max edge touch 0, median optical speed 45.019 px/s. This proves capture integrity and motion only. It does not prove art quality or fade. |
| Scratch front/side duration | **PASS (motion evidence only)** | 1920x1080 front and side manifests each contain 31 frames over 1.0 s. Edge max 0. Front median optical speed 52.682 px/s, side 47.519 px/s. |
| Scratch 3:4 capture | **FAIL for viability** | 1080x1440 manifest is edge-clean and 1.0 s, but active coverage is only 0.00986–0.01177 and mean luma 0.00549–0.00646. Direct frame inspection shows a small isolated bright formation with large black unused area. |
| Edge clipping | **PASS (technical metric)** | All scratch manifests and fresh 1:1 manifest report max edge touch ratio 0. Visual silhouette still requires art review. |
| Fade-out evidence | **UNPROVEN / FAIL for current evidence** | All available captures are 1.0 s or 0.983 s. Luma and coverage trend upward in scratch and fresh 1:1, so no gradual decay window is demonstrated. |
| SimCache | **FAIL** | `simcache_probe_pass=false`. 11,801 alive particles, occupancy 53.125%, 3 interior cavitation hole bins, `cavitation_tearing_detected=true`. Overhang audit warns of single-valued heightfield collapse with max hollow gap 68.45 cm. |
| Runtime contracts | **PASS with untested subcontracts** | Tool returns `runtime_contracts_pass=true`, but LiveSwap and pure-black tests are `tested=false` because no User parameters were exposed. |
| Standalone 60 s at 1080p >=60 FPS | **UNPROVEN** | Repository contains `run_standalone_csv_benchmark.py`, but no fresh 60-second CSV was produced. No `UnrealEditor.exe` binary was found in the workspace for an authorized run. Existing standalone evidence is only short capture/technical scratch evidence and cannot substitute for a real-time CSV benchmark. |

## Visual observations

- `front/frame_0015.png` shows a narrow bright vertical formation with pointed top and many detached droplets. It is edge-clean but does not show a dense continuous ground-connected medium.
- `side/frame_0015.png` shows a thin triangular sheet with long vertical streaks and detached particles. It does not establish the requested large/small morphology hierarchy or filled curl continuity.
- `vertical_3x4/frame_0015.png` is compositionally sparse with the formation occupying a small central region. It is unsuitable as evidence of a filled 3:4 product frame.

## Decision

Candidate remains **not mergeable**. Compile and ownership are technically healthy. SimCache fails due cavitation and heightfield-collapse diagnostics. 3:4 product viability, natural fade-out, and standalone 60-second 1080p performance remain unproven or failed. No commit or push is authorized from this validation.
