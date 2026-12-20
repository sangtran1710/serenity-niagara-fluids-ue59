# Project Situation & Final Art Goals Reset (Autonomous Brief for Codex)

> **Authority Note:** This document supersedes any restrictive legacy assumptions in `00_CODEX_MASTER_PROMPT_UE59.md`, `HOME_REVIEW_RESPONSE.md`, `FINAL_GOAL.md`, or `ANTI_REVIEW_WORKLOG.md` that kept work locked to minor constant tweaks on the `P25M / P25N` baseline or blocked visual lookdev behind uncalibrated Stage-1 numeric scripts. **Read this first and own the solution end-to-end.**

---

## 1. Honest Project Situation (Why We Are Resetting Our Approach)

1. **Where the project stands right now:**
   - After nearly two weeks and dozens of incremental iterations (`P15` through `P25N`, plus an additional post-`P25N` lighting/palette pass), **we still have NOT achieved a visual result that genuinely looks like the target references when placed side-by-side.**
   - This project is now at a **critical make-or-break checkpoint**: sending another incremental variation that still lacks defined tips, still lacks camera-ward depth pull, still has visible particle gaps inside curls, or still snaps off quickly on fade-out will fail acceptance. Conversely, solving this properly gives us both a clean project sign-off and a flagship Unreal Engine 5.9 commercial asset pack.

2. **What we noticed in `ANTI_REVIEW_WORKLOG.md` on `ue59-handoff`:**
   - Your UE 5.9 environment, `VFXForge` plugin indexing (`377` docs), camera/stage setup, and runtime contract checks are working cleanly.
   - **However, do NOT stay trapped in the single-constant `P25N` revert loop.** In `ANTI_REVIEW_WORKLOG.md`, 15 small parameter tweaks on `P25N` were tested and reverted because a rigid Stage-1 SimCache gate failed, preventing `Cold 1:1 Art QC` from ever starting.
   - Even when `P25N` (and its successor) passed `100%` of its custom JSON metrics in our separate test, **a human viewer comparing the video next to the references immediately rejected it** because the core visual read was still wrong (see `References/ArtDirection_Notes_Dec20_Review/IMG_5812.png`, `IMG_5813.png`, `IMG_5814.png`, and `ArtDirection_Notes_Dec20_Review.md`).

3. **Full Creative & Engineering Autonomy (Think From First Principles):**
   - We are intentionally **not** prescribing any formulas, HLSL snippets, emitter topologies, or shader tricks here.
   - You are free to **rethink, simplify, restructure, or completely replace** the current simulation/emission/rendering logic inside `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster` (and `/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25`) however you determine is best in Unreal Engine 5.9.
   - Look at the actual rendered images and motion **early and often**. Never trust a passing JSON number over what a discerning Art Director sees at `1:1` pixel resolution and `60 fps` playback next to the references.

---

## 2. Primary Visual References You Must Compare Against Directly

Before and during lookdev, inspect these exact reference files in `References/` directly:

1. **Primary Motion & Aesthetic Reference (*Dance of Serenity* — WATCH THIS FIRST):**
   - `References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4` (clean `1168x1168 @ 60fps` artwork-only crop of `References/ScreenRecording_11-08-2026 19-10-11_1.mov` — see `00_REFERENCE_MAP_READ_FIRST.md` for every file in `References/`)
   - Annotated *Dance of Serenity* breakdown stills: `References/Ref_Annotated_Deneme.jpg`, `References/ArtDirection_Notes_Dec07/03_Deneme_Extra_452AM.png`, `References/ArtDirection_Notes_Dec09/01_Deneme_Dec09_244AM.png`, `References/ArtDirection_Notes_Dec17/01_Deneme_Dec17.png`
2. **Unified Grain Spacing, Zero-Gap Cloth & Continuous Ground-to-Curl Flow Reference:**
   - `References/ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg` & `References/ArtDirection_Notes_Dec09/03_Insta_Ref_12Step_Board.jpg`
   - `References/ArtDirection_Notes_Dec19_0921AM/Deneme.mp4` (**LEFT HALF ONLY** = *Dance of Serenity* clean non-overlapping ground grains; **RIGHT HALF** = rejected old UE build with over-packed green ground + curl gaps)
   - `References/ArtDirection_Notes_Dec19_0921AM/ArtDirection_Notes_Dec19_0921AM.md`
3. **Defined Pulled "Tips", Thin Sculpted Formations & Vortex Character Reference:**
   - `References/ArtDirection_Notes_Dec19/Deneme.png` (LEFT = unwanted thick blunt fold; **RIGHT `AI SAMPLE` = desired slender formation pulled outward into a sharp, distinct tip**)
   - `References/ArtDirection_Notes_Dec19/Deneme_13.png` (**TOP `AI SAMPLE` = desired slender sculpted curls, vortex eye & pulled tips**; BOTTOM = old UE pass)
   - `References/ArtDirection_Notes_Dec19/IMG_5764_BulbAppearance.png` (example of unwanted thick rounded "bulb" returning entirely to the ground)
   - `References/ArtDirection_Notes_Dec19/ArtDirection_Notes_Dec19_0234AM.md`
   - `References/ArtDirection_Notes_Dec19/CurlNoiseForce_Patreon.uasset` (reference Niagara module asset)
4. **Target `3:4` Vertical Aspect Ratio Diagram:**
   - `References/ArtDirection_Notes_Dec19_0921AM/IMG_5787.webp` (chart showing `3:4` vertical proportions `width:height = 3:4`)
5. **Negative / Rejected Old UE Clips & Bug Callouts You Must Surpass & Eliminate (`DO NOT IMITATE!`):**
   - `References/IMG_4662.mov` — **ROUGH EARLY UE PROTOTYPE (skybox + checkerboard floor) — NOT A TARGET REFERENCE!** Only its `3:4` aspect ratio is relevant; visually our result must match *Dance of Serenity* (`TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4`), NOT `IMG_4662.mov`'s tipless wrinkled surface.
   - `References/ArtDirection_Notes_Dec08/02_ScreenRecording_12-08-2026_00-43-02_1.mp4` — **REJECTED old Dec 08 flat blue/white UE WIP — DO NOT IMITATE!**
   - `References/ArtDirection_Notes_Dec19_0921AM/ScreenRecording_12-19-2026_05-05-46_1.mov` — **BUG CALLOUT recording of an older UE pass** showing particles at the curl edge disappearing **TOO FAST / snapping into dots** (your fade-out must be much slower, smoother, and more gradual than this clip, matching the fading tips in `TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4` and `01_Deneme_Dec17.png`).
   - `References/ArtDirection_Notes_Dec20_Review/IMG_5812.png`, `IMG_5813.png`, `IMG_5814.png` (and `References/ArtDirection_Notes_Dec19_0921AM/IMG_5783.png`–`IMG_5785.png`) — unacceptable particle gaps and isolated dots inside curl formations.

---

## 3. Non-Negotiable Visual & Product Goals (All Must Hold Simultaneously)

Do not trade one goal off against another. The final UE 5.9 result must satisfy **all** of the following together:

### Goal 1 — Clearly Defined "Tips" & Movement Toward the Camera Along the Depth Axis
- From the primary Straight-On view looking into the frame, Curl Noise formations **must have clearly defined, distinct tips** (not blunt rounded walls, sausage ridges, or closed bulbs).
- Formations must feel physically **pulled outward from points on the ground along the depth axis toward the camera**, rotating and forming vortices as they extend — with some formations flowing back into the ground while others pull outward into prominent, sculpted Curl Noise plumes that gradually dissolve.

### Goal 2 — Clear Size & Scale Variation Across Formations
- Curl formations must **not** all share a uniform size or width.
- There must be clear organic scale hierarchy: **some distinctly larger, prominent formations alongside noticeably smaller formations and vortices**, rather than uniform medium-sized folds everywhere.

### Goal 3 — Unified Grain Density: Non-Overlapping Ground + Gap-Free Curl Formations + One Continuous 3D Flow
- **Ground bed:** Dense and rich across the entire container (no bald patches or empty corners), **without particles clumping or overlapping heavily on top of each other** (match the clean grain readability of *Dance of Serenity*, `Deneme.mp4`, and `Instagram_DUrV0NWksl9_Cover.jpg`).
- **3D ground motion:** The ground must not slide solely on a flat 2D horizontal plane — it needs subtle, organic movement along the depth axis as well, so the ground and the Curl Noise formations feel like **one single continuous, organic flow** rather than two disconnected layers.
- **Curl formations:** Tight, cohesive particle spacing within the formations with **virtually zero visible gaps, webby holes, or scattered isolated dots** (zero occurrences of the defects shown in `IMG_5812.png`–`IMG_5814.png` across the entire clip).

### Goal 4 — Genuinely Slow, Gradual, Organic Particle Death / Fade-Out
- When particles at the tips and edges disappear, their death and fade-out must look **genuinely slow, smooth, and gradual in 60 fps motion** (like the slowly dissolving curl tips in `TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4` and `ArtDirection_Notes_Dec17/01_Deneme_Dec17.png`, **much slower and smoother** than the abrupt fade bug shown in `ScreenRecording_12-19-2026_05-05-46_1.mov`).
- Avoid abrupt end-of-life pop-offs and avoid fade behaviors that turn dying regions into sparse, separated polka-dots floating over dark holes.

### Goal 5 — Texture-Driven Colors, `3:4` + `1:1` Parametric Control & Real-Time UE 5.9 Delivery
- **Colors from texture:** Driven cleanly by an exposed `ColorTexture` parameter (swapping textures live at runtime must not reset the simulation, and a pure black `(0,0,0)` texture must render pure black without artificial lift), with natural sculptural lighting/shadow depth and clean pure-black exterior framing (zero frame-edge clipping).
- **Exposed artist parameters & `3:4` format:** Expose clear, intuitive `User.*` parameters in the Niagara Details panel so an artist can adjust overall dimensions/aspect ratio (specifically verifying **both `1:1` square and `3:4` vertical composition** — prepare a **`3:4` showcase** as well as the `1:1` comparison!), particle size/spacing, ground flow & 3D depth movement, curl behavior, formation size hierarchy, fade-out speed, and color/grain contrast.
- **Stock UE 5.9 & `>= 60 FPS` runtime:** Must run on stock Unreal Engine 5.9 (`Niagara` + `NiagaraFluids`, no custom runtime C++ plugin required to use the final `/Game/VFX/SerenityFlow/` asset) at **`>= 60 FPS` mean (`1920x1080` Standalone, `0` hitches `> 50 ms`)**.

---

## 4. Required Self-Critique Before Declaring Completion

Before you consider the task done, perform an **honest, ruthless side-by-side comparison** yourself:
1. Render clean `1920x1080 @ 60fps` videos:
   - **Side-by-Side Comparison** next to `References/ScreenRecording_11-08-2026 19-10-11_1.mov` (**strictly `0` text banners/labels**, only a clean `2px` divider),
   - **Straight-On (`1:1`)**,
   - **Vertical `3:4` Aspect Ratio Showcase** (demonstrating how the system looks in `3:4` format),
   - **Side View** (verifying true 3D height, camera-ward reach, and solid 3D structure),
   - **3/4 Perspective View**, and
   - **`2x` Close-Up** on the curl tips, fade-out, and ground-to-curl transition.
2. Inspect multiple timestamps **and native `1:1` pixel close-ups** across the full duration, and ask yourself honestly:
   - *Do the curl formations genuinely have distinct, defined tips pulling toward the camera along the depth axis — or do they still look like blunt rounded folds?*
   - *Are there clearly larger and smaller formations?*
   - *If someone zooms into any frame (like `IMG_5812–5814`), are the curl sheets free of gaps/scattered dots while the ground remains crisp and non-overlapping?*
   - *Does the particle fade-out truly look slow and gradual in motion?*
   - *Does it look decisively closer to Dance of Serenity & the Dec 19 references than `IMG_4662.mov`?*
3. Only finalize the `/Game/VFX/SerenityFlow/` commercial asset copies, standalone `60s` CSV benchmarks, and deliverables once the visual answer to **all five questions above** is an honest **YES**.
