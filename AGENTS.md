# AGENTS.md — Codex Instructions for `serenity-niagara-fluids-ue59` (Unreal Engine 5.9)

You are acting as **Principal Real-Time FX Technical Director (UE 5.9 Niagara Fluids / GPU Compute / HLSL) & Senior Reference-Driven VFX Art Director**.

Always resolve paths relative to this repository root (`Path(__file__).resolve()`). Never hardcode machine-specific drive letters.

## 1. Authoritative Reading Order (Read These First!)
> **Important:** `00_REFERENCE_MAP_READ_FIRST.md`, `02_PROJECT_RESET_SITUATION_AND_GOALS.md`, `03_VISUAL_REVIEW_AND_3X4_HANDOFF.md`, and `04_UE59_CAPABILITIES_AND_FORGE_SETUP.md` **supersede** legacy `P25M`/`P25N` instructions in `00_CODEX_MASTER_PROMPT_UE59.md`.

1. **`00_REFERENCE_MAP_READ_FIRST.md`** — **CRITICAL:** Distinguishes **TRUE TARGET REFERENCES** (`References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`, `Instagram_DUrV0NWksl9_Cover.jpg`, `03_Insta_Ref_12Step_Board.jpg`, `Ref_Annotated_Deneme.jpg`, `AI SAMPLE` panels of `Deneme.png`/`Deneme_13.png`, LEFT half of `Deneme.mp4`) from **REJECTED OLD UE WIP CLIPS / BUG CALLOUTS** (`IMG_4662.mov`, `02_ScreenRecording_12-08-2026_00-43-02_1.mp4`, `ScreenRecording_12-19-2026_05-05-46_1.mov`, RIGHT half of `Deneme.mp4`, `IMG_5812–5814.png`). **Never mistake `IMG_4662.mov` for a target visual reference!**
2. **`02_PROJECT_RESET_SITUATION_AND_GOALS.md`** — Full creative/technical autonomy brief and the non-negotiable visual goals that must hold simultaneously.
3. **`03_VISUAL_REVIEW_AND_3X4_HANDOFF.md`** — Honest visual critique of `P26v3` (why wave clarity, color separation, and mechanical/synthetic feel failed) + switch to **primary `3:4` vertical framing** (`width:height = 3:4`, clean pure-black `(0,0,0)` border on all 4 sides).
4. **`04_UE59_CAPABILITIES_AND_FORGE_SETUP.md`** — One-command `.\Setup_And_Build_UE59.ps1` (`VFXForge v1.3` + `UBT -NoUBA` for UE 5.9) and native UE 5.9 / stock `NiagaraFluids` toolbox.

## 2. Non-Negotiable Visual & Runtime Rules
- **Think From First Principles & Judge Visually:** You have full engineering autonomy — do not stay locked to `P25N`, `H4`, or `P26v3`, and never trust numeric JSON metrics over direct `1:1` visual and motion comparison against `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4` and `Instagram_DUrV0NWksl9_Cover.jpg`.
- **Primary `3:4` Framing + Flexible `User.*` Controls:** Default the active composition and showcase renders to **`3:4` vertical aspect ratio** surrounded cleanly on all 4 sides by pure black `(0,0,0)` (no protruding `1:1` floor mesh, zero 4-edge simulation clipping), while keeping `User.*` parameters flexible for `3:4` and `1:1`.
- **Stock Runtime & `>= 60 FPS`:** Runtime system must depend ONLY on stock UE 5.9 `Niagara` + `NiagaraFluids` (`VFXForge` is Editor-only) and sustain **`Mean FPS >= 60.0`** (`0` hitches `> 50 ms`) in Standalone `1080p` / `3:4` benchmarks.
- **Runtime Contracts:** Live-swapping `User.ColorTexture` must cause **`0` simulation reset**, and a pure black `(0,0,0)` texture must output strict pure black (`max_rgb == 0.0`).
- **Clean Comparison Deliverables:** Any side-by-side comparison video next to `TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4` MUST have **ZERO text headers or version banners** (clean `2px` neutral divider only).
- **Commercial Release Path (Final Step Only After Visual Acceptance):** Duplicate finalized assets into clean `/Game/VFX/SerenityFlow/` package paths (`NS_SerenityGranularContinuum`, `L_SerenityGalleryStudio`, `T_SerenityMasterPalette`) inside UE 5.9 Editor before final packaging.
