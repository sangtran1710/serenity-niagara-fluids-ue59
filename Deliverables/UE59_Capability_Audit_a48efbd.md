# UE 5.9 / VFXForge v1.3 capability audit

- Repository fast-forwarded to `a48efbd`.
- No UE 5.8 editor was running.
- `Setup_And_Build_UE59.ps1` was run from the repository root. It detected `C:/Users/sang.tran/Epic Games/UE_5.9` and launched the UE 5.9 research editor.
- The older UE 5.9 process holding `19090` was closed so the newly launched editor is the active Forge endpoint on `http://127.0.0.1:19091/mcp`.
- Forge handshake succeeded. The live endpoint reports VFX Forge `0.2.1` and 106 Niagara tools.

## UE 5.9 capabilities verified live

- `Niagara.inspect_simulation_stage_stack` returns all 13 GPU Simulation Stages on `Grid3D_FLIP_FluidControl_Emitter`, including ordered modules, bindings, and usage GUIDs.
- `Niagara.edit_simulation_stage_stack` and add/remove/move stage operations are registered.
- `Niagara.lint_niagara_hlsl_physics` is registered for fast static and numeric physics checks.
- `Niagara.niagara_deterministic_capture` and `Niagara.niagara_parameter_sweep` are registered for fixed-step render evidence and bounded User.* sweeps.
- `Niagara.probe_niagara_simcache` and `Niagara.verify_niagara_runtime_contracts` are registered for SimCache and LiveSwap/pure-black runtime contracts.

## Live system readback

`/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster` is a GPU system with two emitters. The Grid3D control emitter has 13 simulation stages and all reported stage scripts are `NCS_UpToDate`. This confirms the new native SimulationStage inspection surface is usable on UE 5.9.

## Engineering judgment

The new tools are useful building blocks, especially SimulationStage inspection/editing, deterministic capture, SimCache probing and runtime-contract verification. They do not prove the P26 visual target. The current visual architecture still needs a deliberate organic 3D solution, followed by direct front/side/native-3:4 review. I will not add a stage or alter the master system solely because a tool exists.

Release remains blocked until a candidate has visual evidence, stack diagnostics, SimCache, native 3:4 and 1:1 checks, and the required 1080p performance proof.
