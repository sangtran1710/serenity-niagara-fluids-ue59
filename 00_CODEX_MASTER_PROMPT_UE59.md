# HƯỚNG DẪN CLONE & SỬ DỤNG TRÊN MÁY CÔNG TY CHO CODEX (UNREAL ENGINE 5.9)

Repo `serenity-niagara-fluids-ue59` này đã được thiết lập sẵn chuẩn **UE 5.9** và **độc lập 100% (không chứa bất kỳ đường dẫn cứng `D:\...` nào của máy nhà)**, kèm file `AGENTS.md` ở thư mục gốc để Codex tự động nạp bối cảnh ngay khi mở.

### Cách mở nhanh trên máy công ty:
1. Clone repo về máy công ty và chạy script tự động cài đặt cho UE 5.9:
   ```powershell
   git clone https://github.com/sangtran1710/serenity-niagara-fluids-ue59.git
   cd serenity-niagara-fluids-ue59
   powershell -ExecutionPolicy Bypass -File .\Setup_And_Build_UE59.ps1
   ```
   *(Script tự dò đường dẫn cài `UE_5.9` của Epic Games Launcher hoặc biến `$env:UE59_ROOT`, tự build plugin C++ `Plugins\VFXForge` cho **UE 5.9** để mở cổng MCP `http://127.0.0.1:19090/mcp`, và mở sẵn map `/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25`).*
2. Mở **Codex** tại đúng thư mục gốc `serenity-niagara-fluids-ue59` (`AGENTS.md` sẽ tự động được Codex đọc), sau đó copy toàn bộ phần **`MASTER PROMPT FOR CODEX (UE 5.9)`** bên dưới và dán cho Codex chạy.

> **Lưu ý quan trọng về tương thích phiên bản UE 5.9 vs UE 5.8 thương mại (Art Director):**
> File `.uasset` lưu bằng **UE 5.9** sẽ mang `PackageFileVersion UE 5.9` và **không mở ngược trực tiếp được trong UE 5.8** thương mại (trừ khi khách cũng lên 5.9). Tuy nhiên toàn bộ kiến trúc của dự án nằm ở **7 module Scratch Pad Custom HLSL + bảng tham số `User.*`** — nên nếu bản làm trên UE 5.9 của Codex có visual vượt trội hơn, ta có thể xuất trọn bộ code `.hlsl` + thông số từ UE 5.9 nạp ngược về `.uasset` UE 5.8 trong chưa tới 1 phút!

---

# MASTER PROMPT FOR CODEX (COPY EVERYTHING BELOW THIS LINE)

```markdown
You are acting as **Principal Real-Time FX Technical Director (UE 5.9 Niagara Fluids / GPU Compute / HLSL) & Senior Reference-Driven VFX Art Director**.

Your workspace is the root of this self-contained handoff folder (`serenity-niagara-fluids-ue59`). Do NOT hardcode drive letters; resolve all paths relative to the workspace root.

---

## 1. PROJECT OBJECTIVE & CLIENT BRIEF (SERENITY GRANULAR CONTINUUM — *DANCE OF SERENITY* IN UE 5.9)

We are building an organic, museum-grade real-time 3D granular fluid continuum in **Unreal Engine 5.9** (`SerenityFlowUE59/SerenityFlowUE59.uproject`, stock `Niagara` + `NiagaraFluids` plugins only — zero paid/third-party runtime plugins; `VFXForge` is an Editor-only MCP automation plugin) inspired by:
1. **Primary Motion & Macro Silhouette Reference:** Yuma Yanagisawa's *Dance of Serenity* (`References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4` / `References/ScreenRecording_11-08-2026 19-10-11_1.mov` — **NOTE:** `References/IMG_4662.mov` is a rejected rough early UE prototype, NOT a target visual reference; see `00_REFERENCE_MAP_READ_FIRST.md`!).
2. **Primary Grain Spacing, Unified Continuum & 3D Depth Reference (Sent by client Art Director on Dec 19):** `@bacthomsen` 4K granular cloth (`References/ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg`), plus Art Direction's direct comparison clips and annotated callouts (`References/ArtDirection_Notes_Dec19_0921AM/ArtDirection_Notes_Dec19_0921AM.md`, `Deneme.mp4`, `ScreenRecording_12-19-2026_05-05-46_1.mov`, `IMG_5783.png`, `IMG_5784.png`, `IMG_5785.png`, `IMG_5787.webp`, and `References/ArtDirection_Notes_Dec19/ArtDirection_Notes_Dec19_0234AM.md`).

### Mandatory Client & Technical Contracts (ALL Must Pass):
1. **Stock Runtime Portability:** Only stock UE 5.9 `Niagara` + `NiagaraFluids` (`Grid3D_FLIP` / `PBD` + Custom Scratch Pad HLSL) at runtime.
2. **Real-Time 1080p Performance Target:** **`Mean FPS >= 60.0 FPS`** (client explicitly approved ~60 FPS budget for high ~1.8M–2.0M particle density: *"The FPS can drop to around 60. That's absolutely fine with me"*) with **`0` hitches `> 50 ms`** in Standalone `-game -ResX=1920 -ResY=1080 -NoVSync` 60-second CSV benchmarks on both `3/4` and `Straight-On` cameras.
3. **Runtime Texture `LiveSwap` & Pure Black `(0,0,0)` Zero-Lift Contract:**
   - Swapping `User.ColorTexture` at runtime (e.g. `T_SonatFlow_SerenityMasterPalette_V16b` -> Solid Black -> UV Checker -> `V16b`) MUST execute with **`0` simulation reset** (continuous particle positions and particle counts).
   - Sampling pure black `RGB = (0, 0, 0)` MUST output **strict `(0, 0, 0)` (`max_rgb == 0.0`)** — any brightness normalizer or shadow floor MUST be multiplied by a black-protection gate `pb_floor = smoothstep(0.0005, 0.0045, raw_luma)` so `(0,0,0)` is never lifted to dark gray!
4. **Exposed Artist `User.*` Parameters & Dynamic Rectangular Aspect Ratio (`1:1`, `3:4`, etc.):**
   Keep and honor these exposed parameters on `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster`:
   - `User.ColorTexture` (Texture2D — default `/Game/VFX/SonatFlow/Research/T_SonatFlow_SerenityMasterPalette_V16b`)
   - `User.ColorMode` (`2.0` = Texture mode, `1.0` = 4-stripe diagnostic, `0.0` = Neutral gray)
   - `User.BoxHalfExtentX` (`120.0` default for `1:1` square; setting `Hx=90, Hy=120` dynamically reshapes both ground & curls to a clean **`3:4` vertical composition** matching `IMG_5787.webp`!)
   - `User.BoxHalfExtentY` (`120.0` default)
   - `User.HeroFormationScale` (`1.0` default — controls the 1 larger Hero curl formation)
   - `User.FadeOutDurationScale` (`1.0` default — scales the gradual `~1.85–2.25s` tip fade-out)
   - `User.GroundDepthWave` (`1.0` default — scales 3D `+Z/-Z` undulating ground topography)
   - `User.GrainSize` (`~1.08–1.10` cm)
   - `User.PBDCollisionRadius` (`~0.55` cm -> `2 * PBD = 1.10 cm` matching `GrainSize` 1:1!)
   - `User.MineralGrainContrast` (`~0.36`)
5. **100%-Frame `1920x1080` 4-Edge Framing & Clean `0`-Banner Video Deliverables:**
   - Across all `900` frames (`15s @ 60fps`) of `Straight-On`, **`0` frames** may clip or touch any of the 4 outer `1920x1080` screen borders (`x<=2`, `x>=1917`, `y<=2`, `y>=1077`).
   - The Side-by-Side comparison video (`Compare_DanceOfSerenity_Ref_vs_UE59_1080p60.mp4`, Left = *Dance of Serenity* VFR-timestamp-accurate crop, Right = UE 5.9 Straight-On) MUST have **ZERO text headers, ZERO version labels (`v1/v2/v3/v4` strictly forbidden), and only a clean `2px` neutral divider at `x=959..961`**.
   - Also render `Side View` (`CineCamera_SideView`), `3/4 View`, `Straight-On`, and `2x TipCloseup` at `1920x1080 @ 60fps` (`CRF 15`, `yuv420p`).

---

## 2. STEP 0 — INSPECT WORKSPACE, REFERENCES & BASELINE BEFORE WRITING CODE

Read and visually inspect these files first:
1. `01_ARCHITECTURE_AND_ART_QC_DOSSIER.md` — Full 2-emitter / 7-Scratch-Pad-HLSL architecture, UE 5.9 specifics (`ENiagaraSpriteCutoutMode`, GPU SimStage compilation, portable HLSL dump for UE 5.8 backport), and 25-phase physics anti-patterns.
2. `References/ArtDirection_Notes_Dec19_0921AM/ArtDirection_Notes_Dec19_0921AM.md` + visually inspect `IMG_5783.png`, `IMG_5784.png`, `IMG_5785.png`, `IMG_5787.webp`, `Instagram_DUrV0NWksl9_Cover.jpg`, `Deneme.mp4`, `ScreenRecording_12-19-2026_05-05-46_1.mov`, and `References/ScreenRecording_11-08-2026 19-10-11_1.mov`.
3. `Baseline_P25M_Outputs_For_Comparison/` (`P25m_vs_Ref_Board.png`, `P25m_Stage1_VisualProof.png`, `P25m_GateMetrics_Report.json`, `Compare_DanceOfSerenity_Ref_vs_UE58_1080p60.mp4`, `P25m_04_SideView_1080p60_15s.mp4`, `P25m_03_TipCloseup_2x_1080p60_11s.mp4`) and `Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25m_hlsl.py`.
4. `Codex_UE59_Harness/ue59_portable_common.py` and `Codex_UE59_Harness/Tools/niagara_hlsl_physics_lint.py`.

If Unreal Editor 5.9 is not open yet, run `.\Setup_And_Build_UE59.ps1` (or launch UE 5.9 on `SerenityFlowUE59/SerenityFlowUE59.uproject` opening `/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25` and connect to `VFXForge` MCP at `http://127.0.0.1:19090/mcp`; if Visual Studio C++ build tools are unavailable on the machine, you can still drive 100% of UE 5.9 headless/editor automation via UE 5.9's built-in `PythonScriptPlugin` `-ExecCmds="py ..."`).

### Writable Target Assets (Keep Historical Assets Untouched as Clean Backups!):
- Work on `/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster` (or clone it to `NS_Research_UE59_SerenityMaster`) and `/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25`.

---

## 3. CRITICAL ART DIAGNOSIS OF `PHASE 25M` — WHAT ALREADY WORKS VS THE 4 VISUAL FLAWS YOU MUST BEAT ON UE 5.9!

`Phase 25M` (`p25m_hlsl.py`) passed technical performance (`65.86 / 63.50 FPS`, `0` hitches, `1.86M` live particles) and solved top-surface fish-scale overlap (`E1/PBD = 0.985`), **BUT it was HELD in Senior Art QC (`2/4 Weak`) for 4 specific visual flaws visible in `Baseline_P25M_Outputs_For_Comparison/`**:

### Preserve What Already Works (`3.5–4/4`):
- **Crisp non-overlapping top-surface mineral beads (`E1/PBD ~ 0.98–1.02`):** Solved the mushy overlapping worm-tracks of `Deneme.mp4`.
- **True 3D `+Z/-Z` undulating ground dunes (`GroundZStd >= 5.7 cm`, `GroundVzP75 >= 8.0 cm/s`):** Sculptural 3D rolling sand bed in `3/4 View`.
- **Pure Eulerian 3D Curl Continuum (ZERO stiff analytical shark-fins/taco-rails):** Never use rigid `sin(u)*bell*R_curl*sin(theta_roll)` sheet formulas (rejected earlier as mechanical shark fins).
- **1 unmistakably larger Hero formation (`HeroRatio ~ 1.60–1.80x`, `zp99 ~ 96–106 cm`)** flanked by `2–3` compact companion curl folds (`42–62 cm`), `0%` fat high returning bulb, `~20–30%` low recirculating folds, seamless root color match (`Seam CIE ΔE2000 <= 3.8`).

### Eliminate ALL 4 Visual Defects That Held Back `Phase 25M`:

1. **DEFECT 1 — Fragmented Cow-Spot Blotches & Lack of Long Crisp S-Fold Silhouettes (`Compare` video):**
   - *Symptom in P25M:* In *Dance of Serenity* (left of `Compare`), `2–3` broad, sweeping folded sheets (`40–65%` box width) form long, clean, continuous S-curve fold edges (creases). In `P25M` (right), high-frequency `32 cm` curl color warp + over-folded `9.0 @ 76 cm` warp shredded the palette into `8–10` ragged orange/white amoeba blotches with fuzzy borders.
   - *Required Cure:* Eliminate high-frequency color-warp shredding (`det(J) <= 0` MUST be `0.00%` on BOTH geometric warp AND color warp!). Use larger macro ridge scales (`~145–230 cm`) and cohesive sheet advection so **`2–3` broad, sweeping, sculptural folded S-sheets** with long razor-clean fold creases read clearly at `1080p` gameplay/gallery distance.

2. **DEFECT 2 — Motion Tempo `3x` Too Slow / Parked in Place (`4.12 px / 0.25s` vs Reference `12.34 px / 0.25s`):**
   - *Symptom in P25M:* `82.5%` of `P25M`'s Straight-On frame moved `< 0.04 box/s` (vs `2.4%` in Reference). Two bugs caused this: (a) `EVAL_P25M_RIDGE_FIELD` only boiled in the 3rd simplex dimension (`0.135*t`) with zero lateral traveling/orbital drift, keeping ridges parked in the same `(x,y)` spot for 15s; and (b) **Aperture Trap**: `root_sync` (`sigma = 20 cm`, `40 cm` wide!) relaxed E1 `UV`s at `k_relax = 0.28 -> 8.8/s` back to the stationary `ev_uv(x,y,t)`, pinning colors in place while particles slid underneath invisibly!
   - *Required Cure:* Drive the ridge field & color carrier with large-scale incompressible orbital/vortex meandering so entire S-fold waves **sweep and roll across the `240 cm` box** (NEVER add a uniform linear wind vector to E1 that drains upwind walls — keep E1 velocity 100% divergence-free inside the closed box!). Narrow `root_sync` to a tight launch collar (`sigma ~ 5 cm`) and keep open-ground `k_relax <= 0.06/s` so ground grains physically transport their Suminagashi marble veins at **`8.5 – 15.5 px / 0.25s`** (matching Reference `~12.3 px / 0.25s`).

3. **DEFECT 3 — Separated Polka-Dot Gaps at Dying Rims (`IMG_5783.png` defect repeating in `P25m_03_TipCloseup_2x` `t=4.5–5.5s` & `SideView` `t=5.0s`):**
   - *Symptom in P25M:* Shrinking particle diameter (`sz -> 0`) in-place over `1.87s` while the sheet was suspended high in mid-air over dark shadow cavities turned every particle with `w_die < 0.75` into separated orange/green polka-dots (`4–12 px` apart) floating over black holes — the exact defect Art Director rejected in `IMG_5783.png`!
   - *Required Cure:* Keep all rising body & arch-wall particles at `100%` full size. During the slow `~1.85–2.20s` fade-out window, **curl/subduct the dying crest lip OVER and DOWNWARD tangentially onto the colored sand slope / lower sheet** while holding `>= 90%` full bead diameter across the first `60–65%` of the fade (convex shoulder / staggered tip-edge attrition), shrinking to `0` ONLY once nested against the brightly lit underlying sand sheet — **ZERO separated shrinking polka-dots hovering over black holes**!

4. **DEFECT 4 — Hollow Black Railway Tunnels Under Curls in `Side View` (`t=9.5–14.5s`) + `2.65x` Giant Boba Sub-Grains on Slopes (`TipCloseup t=5.5s`):**
   - *Symptom in P25M:* (a) Spawning E2 on a `1.1 cm`-thin line and leaning it `16 cm` sideways at `z = 60 cm` over a `20 cm` bed left huge see-through black empty tunnels underneath the curls in `Side View` (`P25m_04_SideView_1080p60_15s.mp4` `t=9.5..14.5s`). (b) Inflating buried E1 `bedCover` to `2.65x` (`~2.9 cm` spheres) to cheat a flat-floor shadow metric caused giant `3x`-sized green boba marbles to poke visibly out on sloped dunes!
   - *Required Cure:*
     - **HARD BAN `bedCover > 1.16` anywhere on E1** (`max(E1.SpriteSize) / GrainSize <= 1.25` strictly enforced in SimCache!).
     - **Eliminate `Side View` black railway tunnels:** Raise the 3D E1 sand mountain pedestal higher under active wave roots (`H_target` up to `~34–36 cm`) AND stratify E2 into a **volumetric wave wedge** (crisp outer curling silk mantle + volumetric leeward under-buttress / recirculating support slope) or leverage UE 5.9 GPU `SimulationStage` / `StatelessEmitter` / multi-strata continuum so **`Side View` reads as thick, solid, sculptural 3D rolling sand waves from floor to crest (`<= 3.5%` enclosed dark tunnel void)** with a clean curling lip on top!

*(Bonus UE 5.9 Freedom: Because you are running on **UE 5.9**, feel free to explore any UE 5.9 Niagara / NiagaraFluids / GPU Compute / PBD / Grid3D / Sprite Cutout `BVC_EightVertices` optimization that improves visual cohesion, crisp fold lighting, or GPU headroom — as long as runtime uses only stock UE 5.9 plugins and meets all client contracts above! Also save your final `.hlsl` module sources cleanly to disk so they can be back-ported if needed.)*

---

## 4. STRICT DISCIPLINE: 5s NUMPY PROBE -> STAGE 1 FAST GATE -> COLD ART CHECK -> STAGE 2 FULL BENCH & 5 VIDEOS

1. **5-Second NumPy Physics & Linter Gate First:**
   - Validate every warp/curl equation in Python/NumPy (`0.00%` Jacobian folding on BOTH geo & color warps, `niagara_hlsl_physics_lint.py` `0` errors / `0` warnings) before compiling in UE 5.9.
2. **Stage 1 Fast Gate (`< 7 min`, Editor Kept Open, Detach Viewport `nc.set_asset(None)` During Edits for `< 25s` Compile):**
   - Measure SimCache + deterministic `1920x1080` captures across `Straight-On` (`t=6s, 10s, 10.25s, 13.5s`), `3/4` (`t=10s`), `Side View` (`t=6s, 10s, 13.5s`), `IsoE1`, `IsoE2`, and `3:4 Live Test` (`Hx=90, Hy=120`).
   - Enforce ALL quantitative gates INCLUDING:
     - `Total_live` within `60+ FPS` budget (`~1.75M–2.05M`),
     - `E1_top / (2*PBD)` in `[0.92, 1.08]` AND **`max(E1.SpriteSize) / GrainSize <= 1.25`** (`0` giant boba spheres!),
     - `GroundZStd >= 5.5 cm`, `GroundVzP75 >= 1.8 cm/s`, `IsoE1` true `g==0` empty holes `<= 0.03%`,
     - `G_C2_seethrough <= 3.5%`, `high_canopy_gap <= 1.15%`, `Seam CIE ΔE2000 <= 3.8`,
     - **`SO` `0.25s` (`15`-tick) `756px`-ROI Optical Flow median displacement in `[8.5, 16.5] px`** (proving Reference-matched living motion speed!),
     - **`Side View` enclosed under-wave black tunnel void `<= 3.5%`** across `t=6s, 10s, 13.5s`,
     - `HeroRatio >= 1.35x`, `zp99` in `[94, 109] cm`, `high_bulb_return == 0.0%`, `low_vortex_recirc` in `[15%, 35%]`, `fade_duration_s` in `[1.80, 2.30] s`, `3:4 W/H ~ 0.75`, `0` 4-edge clips.
3. **Stage 2 Full Standalone Benchmarks & Clean `1080p60` Deliverables (ONLY After Stage 1 Passes Both Metrics AND Your Brutally Honest `1:1` Visual Inspection!):**
   - Verify `LiveSwap` (`0` sim reset) + `Pure Black (0,0,0)` zero-lift (`max_rgb == 0.0`).
   - Close Editor cleanly (`0` GPU contention) and run **`2 x 60s` Standalone `1920x1080` CSV Benchmarks** (`3/4` + `Straight-On`), asserting **`Mean FPS >= 60.0`** and **`0` hitches `> 50 ms`**.
   - Render 4 clean `1920x1080 @ 60fps` (`CRF 15`, `yuv420p`, `0` text banners) MP4s:
     1) `UE59_01_StraightOn_1080p60_15s.mp4` (`900` frames, `0/900` 4-edge clips)
     2) `UE59_02_3Quarter_1080p60_15s.mp4` (`900` frames)
     3) `UE59_04_SideView_1080p60_15s.mp4` (`900` frames from `CineCamera_SideView`)
     4) `UE59_03_TipCloseup_2x_1080p60_11s.mp4` (`660` frames 2x Lanczos4 closeup)
   - Build **`Compare_DanceOfSerenity_Ref_vs_UE59_1080p60.mp4`** (`1920x1080 @ 60fps`, VFR-safe Reference left, UE 5.9 Straight-On right, `2px` neutral divider at `x=959..961`, **STRICTLY ZERO text headers or version labels**).
   - Extract sequential temporal strips (`t = 2s, 4.5s, 7s, 9.5s, 12s, 14.5s`) + `1:1` native crops from all 5 videos and perform an uncompromising **Anchor `0–4` Cold Art QC** against *Dance of Serenity*, `@bacthomsen`, `Deneme.mp4`, and `IMG_5783–5785` (`<= 2/4` on any axis requires fixing before finishing!). Clean all temporary `_tmp*` frame folders when done.
```


### Gumroad Commercial Release Clean-Path Step (Run Inside UE 5.9 Editor Before Final Export):
When finalizing the commercial Gumroad `.uasset` pack inside UE 5.9 Editor, duplicate/migrate the final master Niagara System, Level, Materials, and Palette from `/Game/VFX/SonatFlow/...` into clean commercial package paths **`/Game/VFX/SerenityFlow/NS_SerenityGranularContinuum`**, **`/Game/VFX/SerenityFlow/L_SerenityGalleryStudio`**, and **`/Game/VFX/SerenityFlow/T_SerenityMasterPalette`** via `unreal.EditorAssetLibrary.duplicate_asset(...)` (so all internal `FSoftObjectPath` references inside the Gumroad product are 100% branded `SerenityFlow` with zero legacy sandbox folder names).

