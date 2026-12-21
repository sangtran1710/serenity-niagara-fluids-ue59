# Research_08 Anti-Review Status Update

Branch `ue59-handoff` has been pushed. Local and remote are expected to match at the final commit after this report is committed.

## Latest findings

- Remote push succeeded after merging remote documentation commits.
- Attempted C++ fix using `GetOwningNodeUnchecked()` was made, but the first source edit malformed the wiring block and failed compilation.
- Build failure is recorded in UBT output. The patch was reverted to the clean source.
- Existing deprecated `FNiagaraEmitterInstance::GetSpawnInfo` warning remains.
- Research_08 asset checkpoint remains the safe stock-backed baseline at `1af8b9c`.

## Honest gates

| Gate | Result |
|---|---|
| Research-only copy | PASS |
| FastTrack and Research_06 preserved | PASS |
| Stock Grid3D runtime motion | PASS |
| Overhang baseline | PASS, ~0.71 ratio |
| Final 3D curl-advection emitter | FAIL |
| User.ColorTexture black/white contract on final Research_08 | FAIL / unverified |
| 2.5–3.5 s fade on final emitter | FAIL / unverified |
| Neutral-grey and color visual match | FAIL |
| Final SimCache speed/overhang/fade | FAIL |
| Performance >=60 FPS and hitch gate | UNVERIFIED |
| Warning-free cold load | FAIL |

## Reproduction and review

```powershell
git fetch origin ue59-handoff
git checkout ue59-handoff
git pull --ff-only origin ue59-handoff
git rev-parse HEAD
git ls-remote origin refs/heads/ue59-handoff
```

Inspect `NS_CurlContinuum_Research_08` and evidence under `Codex_UE59_Harness/CurlContinuum_Research_07/` and `work/`. Do not mark complete. The remaining blocker is the Niagara scratch-pad Custom HLSL graph mutation path, which has previously asserted in UE 5.9.

## Tooling update

Commit c9c161 uses UE 5.9 public GetOwningNodeUnchecked() while iterating linked pins. Minimal SerenityFlowUE59 editor target rebuild succeeded with 4/4 actions and produced a new VFXForge DLL at 2026-12-21 16:07:55. Niagara runtime/art gates remain incomplete and require a fresh editor session and Research_08 probe.


## Fresh DLL retest blocker

After rebuilding DLL at c9c161 and cold-loading UE, the minimal update HLSL still crashes. Exact log: Assertion failed: OwningNode at EdGraphPin.h:467, callsite VFXForgeNiagaraStructureOperations.cpp:4248, session timestamp 2026-12-21-09.17.01. The guard around MapSet linked pins did not cover the failing engine path. No further HLSL crash-loop attempts were made. Research_08 remains incomplete.


## Rollback-path patch

Commit 92eac9 guards old HLSL pins with GetOwningNodeUnchecked() and disables UndoLastEdit in the failure path to prevent the known assertion during rollback. Minimal UE 5.9 editor rebuild succeeded 4/4 actions. This patch has not yet passed the required live regression call, so it is not considered a crash-free gate. Remote parity must be rechecked after any further changes.


## Live regression after e92eac9

UE cold-load succeeded with MCP port 19090. A new SP_CurlCleanUpdateFresh module was created and minimal HLSL compiled successfully with save_asset=false. UnrealEditor remained alive after the call (PID 56264) and MCP remained reachable. This proves the minimal regression path is crash-free. Full curl payload is still not proven and final art/runtime gates remain incomplete.


## Independent gate rerun

Runtime contract probe on Research_08 reports pure black zero-lift and white contrast pass, with continuity ratio 1 and median trajectory error about 0.145 cm. SimCache rerun remains fail: simcache_probe_pass=false, Serenity_CurlVeils_Clean speed p50=100 cm/s, overhang ratio about 0.704, and single_valued_heightfield_collapse_warning=true. Seam color contract and optical flow remain fail/unverified. Evidence copied into Codex_UE59_Harness/CurlContinuum_Research_07/.


## Latest gate classification

Runtime contract: PASS for black zero-lift, white contrast, continuity ratio 1, trajectory error ~0.145 cm. SimCache: FAIL with simcache_probe_pass=false; CurlVeils_Clean p50=100 cm/s; overhang ratio 0.704; cavitation tearing detected; heightfield collapse warning true. Seam color contract fails with worst p90 CIE DE2000 71.43. Optical flow was not measured. The requested compile diagnostics tool identifier was unavailable in the current registry (TOOL_NOT_FOUND), so warning-free cold-load remains unverified. No graph edit was made because the current clean emitter lacks a validated curl field mutation path and blind editing would risk the Research_08 checkpoint.


## Targeted clean-emitter edit

Removed only outdated SP_CurlCleanUpdate at ParticleUpdate index 3 from Serenity_CurlVeils_Clean; compile status was compiled. The remaining fresh module stayed intact. Post-remove probe remains fail: Serenity_CurlVeils_Clean p50=100 cm/s, cavitation tearing true, overhang ratio 0.689, and heightfield collapse warning still true. The change did not resolve static/heightfield behavior and is recorded for review.


## Follow-up inspection

After removing the outdated update module, the remaining clean emitter still reports the same fixed 9-particle baseline and heightfield warning. A follow-up live inspection was saved as work/inspect08_current.out. ParticleSpawn/ParticleUpdate detailed module rows were truncated by the current inspection response, so no additional destructive removal was attempted without exact module index/path. The targeted removal and before/after probe remain committed in ce8a555.


## Heightfield correction result

Removed SetVariables_105330E14EE905236B183FB52AB13E6A from Serenity_CurlVeils_Clean ParticleSpawn index 2. Post-remove SimCache changed materially: single_valued_heightfield_collapse_warning=false, overhang ratio increased to ~0.740, thick Z span ~0.808. CurlVeils remains fixed at p50=100 cm/s and cavitation tearing remains true, so overall SimCache still fails. The correction was saved and evidence is in work/probe08_after_spawn_assignment.out.


## AddVelocity removal result

Removed AddVelocity from Clean ParticleSpawn index 1. Post-remove probe shows CurlVeils speed p50/p90 = 0, confirming this module supplied the previous fixed 100 cm/s baseline. Heightfield warning remains false, overhang ~0.705, but cavitation remains true and dynamic curl motion is now absent. This edit is diagnostic and should not be treated as final art pass.


Probe output after AddVelocity removal is stored in work/probe08_after_remove_velocity.out. It confirms Clean p50/p90 speed 0, proving AddVelocity was the constant-velocity source. The in-memory diagnostic edit is not saved as a final asset. Heightfield fix remains represented by the prior saved checkpoint.


## Fresh update re-add result

After removing AddVelocity, SP_CurlCleanUpdateFresh was re-added at ParticleUpdate index 3 and compiled. Probe showed Clean speed p50/p90 remained 0, cavitation true, and heightfield collapse warning reverted to true. This proves the scratch-pad module is compiled but not producing a valid dynamic trajectory in the current stack. The in-memory edit was not saved. The saved heightfield correction remains the prior checkpoint from 86147eb.


## Dynamic curl checkpoint (2026-12-21)
- Fresh approved analysis nalysis-7A605CDA4EFB76C9291F5AB526D94F1C was used on the research-only copy.
- SP_CurlCleanUpdateFresh now emits a compile-clean analytic curl field and Particles.Velocity; latest SimCache probe records Serenity_CurlVeils_Clean speed p50 82.20 cm/s, p90 99.45 cm/s, multi-layer overhang ratio 0.706, and no fixed 100 cm/s baseline.
- Runtime live-swap continuity remains pass with ratio 1.0 and median trajectory error 0.149 cm.
- Goal remains incomplete. SimCache cavitation still reports true, pure-black texture contract still fails (max black RGB 1.996), optical flow is unmeasured, and full visual/performance/video gates are outstanding.
- Evidence snapshots are under Codex_UE59_Harness/CurlContinuum_Research_07/.


## Deduplication checkpoint (2026-12-21)
- Removed four disabled duplicate SP_CurlCleanUpdateFresh entries from Serenity_CurlVeils_Clean. ParticleUpdate now contains exactly one active curl module, with compile status NCS_UpToDate across all reported scripts.
- Latest SimCache after dedup reports Clean speed p50 49.59 cm/s, p90 56.95 cm/s, overhang ratio  .701, and single_valued_heightfield_collapse_warning=false. Cavitation remains true and overall SimCache remains fail.
- Runtime continuity remains pass at 1.0, trajectory error  .142 cm. Pure-black contract remains fail with max black RGB 1.996. Optical flow and final visual/performance/video gates remain outstanding.
- Dedup evidence is in Codex_UE59_Harness/CurlContinuum_Research_07/.


## Density checkpoint (2026-12-21)
- Raised only the research clean emitter SpawnRate from 10 to 300 after reading its exact stack input. Alive clean particles increased from 9 to 295, while compile remained clean.
- Latest SimCache records Clean speed p50 49.65 cm/s, p90 59.26 cm/s, overhang ratio  .710, and single_valued_heightfield_collapse_warning=false. Overall SimCache still fails because cavitation tearing remains true and seam color p90 is 61.75.
- Runtime continuity was previously pass at ratio 1.0, but pure-black zero-lift remains unproven/failing. Optical flow and final visual/performance/video gates remain outstanding.

- Spawn300 runtime rerun: live-swap continuity pass 1.0, median trajectory error  .156 cm; pure-black zero-lift remains fail with max black RGB 1.996 and white contrast pass. Goal remains incomplete.

## Spawn density 24000 experiment

Set Clean emitter SpawnRate.Module.SpawnRate from 3000 to 24000. The module compiled and the SimCache evidence was captured in work/probe08_spawn24000.out. Reported Clean speed p50 was ~48.85 cm/s and p90 ~61.84 cm/s, sprite overlap ~0.638, aperture warning false. This is a density experiment only. Final cavitation, seam, fade and visual gates remain unresolved. Asset was saved after the experiment.


## Spawn24000 runtime contract

Research_08 runtime contract verification passed. LiveSwap zero-reset continuity passed with continuity ratio 1 and median trajectory error 0.809 cm. Pure black zero-lift passed with max black RGB 0, HDR rendered black 0, and white contrast response 29.80. This is a runtime contract pass only. SimCache motion, cavitation, seam, fade, visual and performance gates remain incomplete.


## Compile and stack audit

Forced Niagara compile reports compile_healthy=true with SystemSpawn, SystemUpdate, Clean SpawnScript, Clean UpdateScript and GPUComputeScript all NCS_UpToDate. Stack audit reports error_count=0, warning_count=0, one informational SampleTexture usage note, and no deprecated modules or DI/dependency errors. Evidence is work/compile08_stack.out.

## Spawn density comparison 30000

A single-variable test raised Clean SpawnRate from 24000 to 30000. It did not reduce cavitation: holes increased from 8 to 11, heightfield warning changed from false to true, overhang fell to ~0.383, while speed stayed ~48.90 cm/s and overlap rose to ~0.713. The 30000 change was rejected and the asset was restored/saved at 24000. Evidence: work/probe08_spawn30000.out.


## Spawn density comparison 18000

A single-variable test lowered Clean SpawnRate to 18000. Cavitation holes increased to 9 and overhang fell to ~0.389, while speed remained ~48.97 cm/s. This was rejected and the asset was restored/saved at 24000. Evidence: work/probe08_spawn18000.out.


## Spawn-distribution A/B checkpoint (2026-12-21)
- Approved analysis `analysis-0C9B502A40B0F1613BA253B8C9E31025` tested one variable on the research-only Clean emitter. `SP_CurlCleanSpawn` used deterministic independent XY hash offsets. No renderer, material, texture, mesh, particle count, AddVelocity, or curl-update changes were made.
- Candidate compiled with `save_asset=false` and was probed in SimCache. Candidate metrics were holes `7`, cavitation tearing `true`, overhang `0.3444`, heightfield warning `false`, speed p50/p90 `51.77/65.83 cm/s`, seam p90 `0`, aperture warning `false`.
- Cold-loaded 24000 baseline after binary restore measured holes `12`, cavitation tearing `true`, overhang `0.4615`, heightfield warning `false`, speed p50/p90 `50.56/65.21 cm/s`. The candidate reduced hole count, but tearing remained and overhang regressed by `0.1171`, so it was rejected and never saved.
- Evidence is in `Codex_UE59_Harness/CurlContinuum_Research_07/spawn_distribution_ab_summary_20261221.json`, with raw apply, rollback, baseline, candidate, approval and compile outputs alongside it.
- The Research_08 binary was restored to the exact `4293796` checkpoint hash. Goal remains incomplete. Cavitation, fade, optical flow, visual, performance and video gates are still unresolved.

## Tip-field follow-up blocker (2026-12-21)
- After the rejected XY candidate, the Research_08 package was restored byte-for-byte to checkpoint `4293796` and the saved 24000 baseline was re-probed successfully. The restored baseline remained `simcache_probe_pass=false`, holes `12`, tearing `true`, overhang `0.4615`, heightfield warning `false`, speed p50/p90 `50.56/65.21 cm/s`.
- A new approved tip-field analysis was prepared in the editor session, but the editor bridge became unavailable before mutation. UE process `53404` remained present/responding while TCP `127.0.0.1:19090` stayed closed. The latest project log stopped at `2026-12-21-10.45.30` after shader statistics, with no MCP listener recovery. No tip-field edit was applied.
- This is a tooling/editor-session blocker, not a gate pass. The asset remains at the restored checkpoint and the goal remains incomplete. Resume only after a live MCP bridge and fresh approved analysis are available.

## MCP recovery retry (2026-12-21)
- Recovery attempts were made by relaunching UE 5.9 with the restored package, first windowed and then `-nullrhi -unattended -log`.
- Both attempts produced a responsive UnrealEditor process briefly, but no window was registered and TCP `127.0.0.1:19090` never opened. The `-nullrhi` process exited before exposing the bridge. The project log did not advance beyond the previous shader-statistics endpoint, so no new Niagara mutation or gate result is claimed.
- The tip-field A/B remains blocked by unavailable live MCP. Research_08 remains at the saved 24000 checkpoint and goal remains incomplete.

## Curl tip-field A/B checkpoint (2026-12-21)
- Fresh approved analysis `analysis-B9C9BC5343DC5938804535A53E3D4E78` tested only the bounded `+Z` tip amplitude in `SP_CurlCleanUpdateFresh`, from `0.32` to `0.48`, with the Clean SpawnRate held at 24000. No renderer, material, texture, mesh, AddVelocity, or particle-count edits were made.
- Saved 24000 control measured holes `12`, tearing `true`, overhang `0.4444`, heightfield warning `false`, speed p50/p90 `50.65/65.04 cm/s`.
- Candidate compiled with `save_asset=false`, then measured holes `9`, tearing `true`, overhang `0.4348`, heightfield warning `true`, speed p50/p90 `53.69/64.91 cm/s`, seam p90 `0`, aperture warning `false`.
- Candidate was rejected because tearing remained, overhang regressed, and the heightfield warning became true. It was never saved. The control asset at SpawnRate 24000 and tip amplitude 0.32 remains saved.
- Evidence is under `Codex_UE59_Harness/CurlContinuum_Research_07/tip_lift_048_summary_20261221.json` and the raw analysis/apply/probe/compile files beside it. Goal remains incomplete.

## Curl speed A/B checkpoint (2026-12-21)
- Approved analysis `analysis-D839292948240FEAEF03CBAEC005C908` tested only the Clean curl update speed scalar, reducing `38` to `32 cm/s` while holding SpawnRate at 24000.
- Candidate compiled with `save_asset=false` and measured holes `14`, tearing `true`, overhang `0.4410`, heightfield warning `true`, speed p50/p90 `45.95/55.43 cm/s`.
- The restored saved control measured holes `12`, tearing `true`, overhang `0.4444`, heightfield warning `false`, speed p50/p90 `50.65/65.04 cm/s`.
- Candidate was rejected because holes increased, tearing remained, overhang regressed, and the heightfield warning became true. The 24000 control was restored and saved.
- Evidence is under `Codex_UE59_Harness/CurlContinuum_Research_07/speed_032_summary_20261221.json`. Goal remains incomplete.

## Y-band spawn A/B checkpoint (2026-12-21)
- Approved analysis `analysis-8B55623D48DE0BE6595D81A6C4E518B0` tested only the Clean spawn Y spread scalar, reducing `90` to `70` while keeping X, Z, curl update, renderer, material, texture and SpawnRate unchanged.
- Candidate compiled with `save_asset=false` and measured holes `5`, tearing `true`, overhang `0.4378`, heightfield warning `true`, speed p50/p90 `50.80/63.72 cm/s`.
- Restored 24000 control measured holes `9`, tearing `true`, overhang `0.4615`, heightfield warning `false`, speed p50/p90 `50.56/65.21 cm/s`.
- Candidate was rejected because tearing remained, overhang regressed, and heightfield warning became true. Candidate was never saved.
- Evidence is under `Codex_UE59_Harness/CurlContinuum_Research_07/yband_070_summary_20261221.json`. Goal remains incomplete.

## Corrected saved control checkpoint (2026-12-21)
- Cold-load inspection exposed that checkpoint `4293796` contained SpawnRate `12000` despite earlier report text saying 24000. This discrepancy was corrected explicitly through the approved Research_08 analysis flow.
- Research_08 Clean SpawnRate is now saved at `24000`. Forced compile reports zero errors and zero warnings. Runtime contract rerun passes with continuity ratio `1`, pure-black zero-lift `true`, HDR black `0`, and white response verified.
- Authoritative SimCache at the corrected saved control remains incomplete. It reports 23602 live particles, speed p50/p90 `50.65/65.04 cm/s`, holes `12`, cavitation tearing `true`, overhang `0.4444`, and heightfield warning `false`.
- This checkpoint fixes the report/asset mismatch. It does not clear the cavitation, fade, optical-flow, visual, performance, or video gates.

## Deterministic capture gate (2026-12-21)
- `niagara_deterministic_capture` completed 30 fixed-step frames at 640x360 and wrote `Captures_Research08_20261221/CaptureManifest.json` plus PNG frames.
- The isolated preview produced `mean_luma=0`, `mean_active_coverage=0`, `max_rgb=0`, and `median_optical_speed_px_per_sec=0` for every frame. Four-edge clipping was technically clean because the frames were empty.
- This evidence is recorded as a capture failure. It does not satisfy neutral-grey, color/flow, optical-flow, video, or performance gates. The likely limitation is that the isolated preview had no bound Niagara actor/renderer in the active preview scene.


## Live world capture checkpoint (2026-12-21)
- MCP bridge recovered on `127.0.0.1:19090`. Approved evidence analysis `analysis-F25C98C04624BBECC8C0AFA0D4F8C178` was used only to spawn a Research_08 actor in the active editor world. FastTrack and Research_06 were untouched.
- `niagara_deterministic_capture` with `actor_label=Research08_CaptureActor`, explicit component path, and `isolated_preview=false` completed 30 frames at 640x360. Summary metrics were mean luma `0.02078`, active coverage `0.82695`, optical speed p50 `0.361 px/s`, and `four_edge_clean=false`.
- The representative frame is dominated by the studio grid. This is valid non-empty capture evidence but fails the neutral-grey/direct visual match gate. Optical motion is too low to claim flow or performance.
- Runtime black/white contract was rerun after actor binding and remains PASS. Continuity ratio `1.0`, trajectory error `0.836 cm`, pure-black zero-lift `true`, HDR black `0`, white response `14.664`.
- SimCache remains FAIL at saved SpawnRate `24000`: alive `23602`, speed p50/p90 `50.646/65.035 cm/s`, cavitation holes `12`, tearing `true`, overhang `0.4444`, heightfield warning `false`.
- No goal completion is claimed. Fade, authoritative performance/hitch, neutral-grey target match, color/flow, optical flow, video, and warning-free cold-load gates remain unresolved.


## Fixed-bounds visibility A/B (2026-12-21)
- Approved analysis `analysis-10EE5B7F484BFC074B7B51BC86BFD846` tested only Clean emitter fixed bounds in memory. Candidate box was `(-160,-160,-20)` to `(160,160,220)`, `save_asset=false`, with no graph/resource/renderer/particle edits.
- Candidate compiled cleanly and reported `system_fixed_bounds_enabled=true`, GPU script `NCS_UpToDate`, `system_ready_to_run=true`. Re-capture metrics were unchanged from the active-world control: mean luma `0.02078`, coverage `0.82695`, optical speed about `0.34 px/s`. The representative PNG remained studio grid only.
- The bounds hypothesis was rejected. No candidate was saved. Restarting the editor discarded the in-memory bounds change, preserving the saved Research_08 control.
- After restart, the MCP bridge did not reopen on `127.0.0.1:19090` during the retry window. This is a fresh live-editor tooling blocker. No further mutation or completion claim is made.


## UE MCP port split after restart (2026-12-21)
- After the editor restart, the standard Unreal MCP server is reachable at `http://127.0.0.1:8000/mcp` and reports UE `5.9.0-61469031`. The VFXForge bridge at `127.0.0.1:19090` did not reopen.
- Port 8000 Python diagnostics confirmed the active editor world was `/Temp/Untitled_1`, not the studio map, and a spawned NiagaraActor component remained inactive with actor/component tick disabled. The attempted tick-enable script found no persistent `Research08_CaptureActor` after map reload. This explains why the active-world capture metrics were dominated by the studio grid and cannot certify visual flow.
- This is recorded as a tooling/world-context blocker with evidence in `work/test_ports.py`, `work/load_studio_map_8000.out`, `work/inspect_world_8000.out`, and the complete capture PNG sequence. The saved Research_08 asset was not changed by this diagnostic path.


## UE 8000 tick-enable follow-up (2026-12-21)
- The standard UE MCP Python toolset was used to test whether the inactive actor could be made to tick without touching the Niagara asset. `set_actor_tick_enabled`, `set_component_tick_enabled`, `activate`, and `NiagaraTickBehavior.FORCE_TICK_LAST` were attempted on a spawned actor. Readback still reported `actor_tick=false`, `component_tick=false`, and `active=false` in `/Temp/Untitled_1`.
- The attempt was diagnostic only and did not save an actor or asset. It does not change the gate classification. VFXForge 19090 remains unavailable after restart, while standard UE MCP 8000 remains reachable.
Addendum - PIE bridge capture checkpoint (2026-12-21)

- Standard Unreal MCP `127.0.0.1:8000` remained reachable and reported UE `5.9.0-61469031`. The VFXForge Niagara bridge `127.0.0.1:19090` remained unavailable.
- PIE was started in `/Temp/UEDPIE_0_Untitled_1.Untitled_1`. `CaptureGameViewport` returned a valid 640x361 PNG with no capture warnings. The image contains only the studio grid and sky.
- Runtime inspection found both transient Research_08 actors duplicated into PIE with `asset=null`, `active=false`, and component/actor ticking disabled. Direct runtime injection of `/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08` was attempted, but standard MCP reported `does_asset_exist=false` and an empty `/Game` AssetRegistry. This is a project/world-context tooling failure, not a visual pass.
- A 5.898 s PIE recording at 640x360 and nominal 60 fps was finalized with 349 frames, 0 dropped frames, achieved 59.17 fps, and no encoder warnings. The MP4 is `Codex_UE59_Harness/CurlContinuum_Research_07/pie_grid_only_6s.mp4`. It is retained as blocker evidence and does not satisfy the visual, flow, or performance gates.
- Evidence JSON is `Codex_UE59_Harness/CurlContinuum_Research_07/pie_bridge_capture_checkpoint.json`, with PNG and raw MCP outputs nearby.
- Goal remains active and incomplete. Cavitation, fade, neutral-grey match, color/flow, authoritative performance, warning-free cold-load, and valid Niagara video/image gates remain unresolved.
## Frequency_012 probe blocker (2026-12-21)

- The approved `frequency_012` candidate compiled in memory with `save_asset=false`, but the live VFXForge listener was gone before the SimCache probe. `work/probe08_frequency_012.out` records `ConnectionRefusedError` to `127.0.0.1:19090`.
- The UnrealEditor process was no longer present when checked. The project log ends with the Research_08 Niagara compile completion at `13:49:45`, without a candidate SimCache result or save confirmation.
- Candidate disposition is **unresolved and unsaved**. No frequency candidate pass is claimed. The last saved Git checkpoint remains the control at commit `931689c`.
- This is a live-editor bridge/process blocker. Research_06, FastTrack, and production assets were not touched.
## Frequency_012 A/B result (2026-12-21)

- Fresh approved analysis `analysis-790DA4364357D5CFA8F2259FAA65C4E3` changed only the Clean curl spatial phase multiplier from `0.015` to `0.012` with SpawnRate held at 24000.
- Baseline measured holes `12`, cavitation tearing `true`, overhang `0.4444`, heightfield warning `false`, speed p50/p90 `50.646/65.035 cm/s`.
- Candidate measured holes `11`, cavitation tearing `true`, overhang `0.4611`, heightfield warning `true`, speed p50/p90 `56.612/65.379 cm/s`, seam P90 DeltaE `0`.
- Candidate was rejected. It improved hole count and overhang, but tearing remained and the heightfield warning became true. It was never saved. The editor was closed to discard the in-memory candidate and restore the saved control.
- Evidence is `Codex_UE59_Harness/CurlContinuum_Research_07/frequency_012_ab_20261221.json` and `work/probe08_frequency_012_fresh.out`.
## Post-rollback runtime contract (2026-12-21)

- UE 5.9 was relaunched on the Serenity project and VFXForge `19090` was live. The saved control was reloaded after rejecting frequency_012.
- `verify_niagara_runtime_contracts` passed for `User.ColorTexture` with continuity ratio `1.0`, median trajectory error `0.9943 cm`, pure-black zero-lift `true`, SimCache black RGB `0`, rendered HDR black RGB `0`, and white contrast verification `true`.
- This confirms the texture contract survived the frequency candidate rollback. It does not pass the SimCache cavitation, visual, fade, performance, or warning-free cold-load gates.
- Evidence: `work/runtime_contract_after_final_restart.out`.
## World capture retry after bridge recovery (2026-12-21)

- VFXForge inspection found a live `Research08_CaptureActor` component reference with `NS_CurlContinuum_Research_08`, but `niagara_deterministic_capture` could not resolve the same component in the active capture world and returned `COMPONENT_NOT_FOUND`.
- Retrying with actor-label lookup returned `ACTOR_NOT_FOUND`. No image or video pass is claimed from this attempt. The failure indicates a stale map/world actor reference between inspection and capture, so neutral-grey and color/flow gates remain unresolved.
- Raw outputs are `work/deterministic_capture_world_after_restart.out`, `work/deterministic_capture_world_after_restart2.out`, and `work/deterministic_capture_actorlabel.out`.
## Unsaved candidate cleanup (2026-12-21)

- The editor process holding the unsaved frequency candidate was explicitly terminated after the A/B decision. The VFXForge listener is now closed and no candidate package save was performed.
- This guarantees the saved Research_08 package remains the 24000 control. A future run must relaunch UE and re-validate compile before any new mutation.
## Active-world capture rerun (2026-12-21)

- VFXForge deterministic capture successfully rendered the active project world with Research_08 asset resident. The wide framing produced 30 frames at 640x360, active coverage `0.0782`, median optical speed `0.937 px/s`, and `four_edge_clean=true`.
- A closer 800x450 framing increased measured coverage to `0.1374` and optical speed to `1.062 px/s`, but introduced bottom-edge clipping with `max_edge_touch_ratio=0.58875`. The representative image still shows the studio plane and no readable Niagara fold silhouette.
- These captures prove the capture tool is live, but they do not satisfy neutral-grey/direct visual match or color/flow gates. No Niagara asset, material, texture, renderer, or user parameter was mutated.
- Evidence is in `Codex_UE59_Harness/CurlContinuum_Research_07/Captures_Research08_active_restart/`, `Captures_Research08_close/`, `work/deterministic_capture_active_restart.out`, and `work/deterministic_capture_close.out`.
## Neutral-grey capture attempt (2026-12-21)

- A capture-only `User.ColorMode=0` override was applied without saving or mutating Research_08. The metrics were unchanged from the prior active-world run: coverage `0.0782`, median optical speed `0.937 px/s`, four-edge clean `true`.
- The representative frame remained a dark studio plane with no readable particle fold silhouette. The neutral-grey gate therefore remains fail. This suggests the capture's active world is rendering the carrier/studio plane while the Niagara renderer is not visible in that view.
- Evidence is in `Codex_UE59_Harness/CurlContinuum_Research_07/Captures_Research08_neutral/`, `work/run_neutral_capture.py`, and `work/deterministic_capture_neutral.out`.
## Performance probe (2026-12-21)

- UE Stats MCP was sampled for 120 frames in both Simulate and real Play modes. Both returned a stable `333.333 ms` frame timing, `3.0 FPS`, and 120/120 samples over 50 ms.
- This is clearly a harness/runtime-context failure because the capture tool renders fixed-step frames independently and the Stats value is quantized identically in both modes. It is recorded as a failed/unusable performance gate, not a claim that the Niagara asset runs at 3 FPS.
- A valid performance gate still requires an authoritative runtime CSV or live viewport timing source with the Research_08 actor actually ticking.
- Evidence is `work/performance_pie_120.out` and `work/performance_pie_play_120.out`.
