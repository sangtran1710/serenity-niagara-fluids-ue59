# SerenityFlow UE 5.9 — Home Review Handoff

## Scope of this checkpoint

This commit prepares the renamed `SerenityFlowUE59` Unreal Engine 5.9 project for review from the home workstation. It records the editor/plugin build repair, the P25N HLSL candidate deliverables, and the current validation state.

## Completed

- Renamed the project and folder to `SerenityFlowUE59` so the Unreal project name stays within the editor's 20-character limit.
- Updated repository scripts, documentation, and MCP test references to the new project name.
- Updated VFXForge plugin metadata from `EngineVersion: 5.8.0` to `5.9.0`.
- Rebuilt the Editor-only VFXForge plugin against UE 5.9 successfully. Build result was `280/280` actions with `UnrealEditor-VFXForge.dll` linked.
- Verified VFXForge MCP at `http://127.0.0.1:19090/mcp`.
- Verified the existing Niagara system compiles with `compile_healthy: true` and `NCS_UpToDate` scripts.
- Ran `niagara_hlsl_physics_lint.py` on the existing system and the seven P25N candidate modules. Result was `0 errors / 0 warnings`.
- Added the seven candidate HLSL modules and parameter manifest under `Deliverables/UE59_Serenity_P25N_HLSL/`.

## P25N candidate changes represented in the deliverables

- Broad ridge scales around 148 cm and 230 cm for two to three readable sweeping folds.
- Orbital and meandering motion fields without a uniform linear wind in the closed E1 box.
- `root_sync` collar around 5.4 cm and open-ground relaxation of `0.055/s`.
- E1 `bedCover` cap of `1.15`.
- Ground pedestal target around 34.5 cm.
- E2 split of 68% outer mantle and 32% under-buttress.
- Crest fade that holds bead size through 62% of the fade before subduction and reintegration.
- Pure-black color gate using `smoothstep(0.0005, 0.0045, raw_luma)`.

## Current blocker

The P25N modules are deliverables for review. They have not been written into the Niagara asset yet. The MCP Knowledge index currently reports `indexed_document_count: 0`, and the approved visual-analysis request fails with `KNOWLEDGE_REFERENCE_NOT_FOUND` for the known Playbook receipts. This must be repaired or explicitly approved at home before Niagara mutation proceeds.

## Review request for the home workstation

Please inspect this commit and write a response file named `HOME_REVIEW_RESPONSE.md` at the repository root. Include:

1. Whether the project rename and VFXForge UE 5.9 build are acceptable.
2. Whether the P25N HLSL design is ready to apply through MCP.
3. The exact fix or setup steps needed for the MCP Knowledge index and approved analysis gate.
4. Any required changes to `.gitignore`, scripts, or deliverables.
5. The next setup command sequence to continue safely.

Please do not mark Stage 1 or Stage 2 Art QC as passed from this checkpoint. No SimCache, deterministic visual proof board, 60-second standalone CSV benchmarks, or final UE 5.9 videos are included yet.
