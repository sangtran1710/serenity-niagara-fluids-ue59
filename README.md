# Serenity Organic Granular Fluid Continuum — Unreal Engine 5.9 Edition

Real-time 3D granular & Suminagashi organic curl continuum built on **Unreal Engine 5.9** stock `Niagara` + `NiagaraFluids` (`~1.85M` live 3D particles at `60+ FPS` `1920x1080` Standalone).

## Repository Layout
- `AGENTS.md` & `00_CODEX_MASTER_PROMPT_UE59.md` — Master prompt & autonomous engineering instructions for **Codex** on UE 5.9.
- `01_ARCHITECTURE_AND_ART_QC_DOSSIER.md` — 2-emitter / 7-Scratch-Pad-HLSL technical architecture, lighting/camera setup, UE 5.9 notes, and 25-phase physics anti-patterns.
- `Setup_And_Build_UE59.ps1` — 1-command Windows setup script: auto-detects `UE_5.9`, compiles the Editor-only `VFXForge` MCP plugin (`http://127.0.0.1:19090/mcp`), and launches `/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25`.
- `SerenityNiagaraFluids/` — Unreal Engine 5.9 project (`"EngineAssociation": "5.9"`), `Config/`, `Content/`, and `Plugins/VFXForge/` source.
- `References/` — Reference videos (*Dance of Serenity*, `@bacthomsen` 4K granular cloth) and complete verbatim visual feedback history.
- `Codex_UE59_Harness/` — Portable zero-hardcoded-path Python + HLSL automation harness, `niagara_hlsl_physics_lint.py`, `stage1_gate_fuse.py`, and clean `0`-banner VFR-safe Side-by-Side video builder (`build_clean_ref_vs_ue59.py`).
- `Baseline_P25M_Outputs_For_Comparison/` — Current `Phase 25M` `1080p60` videos (`Compare`, `SideView`, `StraightOn`, `3Quarter`, `2x TipCloseup`), visual proof boards, and benchmark metrics to benchmark UE 5.9 improvements against.

## Quick Setup (Office Workstation)
```powershell
git clone https://github.com/sangtran1710/serenity-niagara-fluids-ue59.git
cd serenity-niagara-fluids-ue59
powershell -ExecutionPolicy Bypass -File .\Setup_And_Build_UE59.ps1
```
Then open **Codex** in this directory (it automatically loads `AGENTS.md`), or paste the prompt block from `00_CODEX_MASTER_PROMPT_UE59.md`.
