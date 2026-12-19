# Serenity UE 5.9 P25N candidate

This folder contains the seven generated Scratch Pad HLSL modules and the parameter manifest for the P25N candidate. The modules are generated from `Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py` with repository-relative paths.

## Validated locally

- All seven modules pass `niagara_hlsl_physics_lint.py` with 0 errors and 0 warnings.
- The candidate uses broad 148/230 cm ridge scales, orbital meander, a 5.4 cm root-sync collar, open-ground relaxation of 0.055/s, a 1.15 bed-cover cap, a 34.5 cm ground pedestal, a 68/32 mantle-to-under-buttress split, and a 62% fade-size hold.
- Pure-black protection uses `smoothstep(0.0005, 0.0045, raw_luma)`.

## Pending UE validation

The UE 5.9 Editor was launched. The Editor-only VFXForge build failed after 193 of 280 compile actions, so the setup script disabled VFXForge and enabled the stock PythonScriptPlugin fallback. No Niagara asset was overwritten by this handoff step. SimCache, GPU compile, Stage 1 visual proof, standalone 60-second benchmarks, video renders, and commercial asset duplication remain pending until the candidate is applied through UE automation and independently verified.
