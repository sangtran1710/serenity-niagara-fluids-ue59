# UE 5.9 Niagara SimCache Probing, Fast Compilation & Runtime Verification (`TECH_NIAGARA_SIMCACHE_0013` / `TECH_NIAGARA_UE59_0014`)

## 1. Fast Scratch Pad Compilation (`< 10s`) Without Editor Stall
- Updating multiple Scratch Pad HLSL modules while a level `NiagaraActor` is actively ticking `Grid3D FLIP` triggers redundant GPU shader permutations per module edit.
- Before batch-updating Scratch Pad HLSL via MCP, temporarily detach the component (`nc.set_asset(None)`), apply all 7 module updates with `save_asset=False`, compile and save once, then rebind `nc.set_asset(sys_asset)` and `nc.reinitialize_system()`. Keep hard timeouts (`<= 240s`) on all RPC and subprocess calls.

## 2. SimCache Ground-Truth Verification & Optical Flow Parity
- Always cross-check 3D `UNiagaraSimCache` particle kinematics (`alive count`, `zp99_cm`, `hero_vs_companion_height_ratio`, `G_G_empty_4cm_bins_max <= 4`, `CIE dE2000 root seam <= 4.0`, `fade_duration_s in [1.75, 2.35]`, `temporal autocorrelation <= 0.25`) against rendered `1920x1080` screen-space metrics (`0.25s` Optical Flow median displacement in `[8.0, 16.5] px` on the `756x756` box ROI, `0 / 900` 4-edge clipped frames, `side_top_clip_max_luma == 0`, and `side_enclosed_tunnel_void <= 4.0%`).

## 3. Standalone 60-Second CSV Profiling & Runtime Contracts
- Close the Editor before running `-game -ResX=1920 -ResY=1080 -NoVSync -d3d12` Standalone 60-second CSV benchmarks (`CsvProfile Start` / `Stop`). Warm up D3D12 PSOs for `>= 20s` (`>= 600` ticks) before starting the first CSV capture so cold PSO compilation does not introduce startup hitches (`0` hitches `> 50 ms`, `Mean FPS >= 60.0` on both `3/4` and `Straight-On` cameras).
- Verify `User.ColorTexture` `LiveSwap` continuity (`System.Age` advancing monotonically with `> 1.0M` active curtain particles and `0` simulation reset) and strict `(0, 0, 0)` pure-black zero-lift (`max_rgb <= 1e-5` on both emitters).
