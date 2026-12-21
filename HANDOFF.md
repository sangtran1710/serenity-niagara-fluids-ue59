# HANDOFF — Serenity Organic Granular Fluid Continuum UE5.9

## Goal and constraints

Continue the Serenity Niagara work toward the positive *Dance of Serenity* target in UE `5.9.0-61469031`. The next implementation must replace the failed static heightfield-like FastTrack candidate with a true unified 3D particle continuum driven by divergence-free curl advection, with hero/meso folds, camera-ward tapered tips, 25–35% calm bed, 2.5–3.5 s alpha fade, and a real `User.ColorTexture` contract. Completion requires direct target comparison and committed evidence. Keep one UE/MCP writer. Work in research-only copies. Do not touch production, V18 scalars, or start V19.

## Current state

- Repository `E:\FX Art Insane\serenity-niagara-fluids-ue59`, branch `ue59-handoff`, HEAD `0a34fe5`.
- Latest anti-review is `09_ANTI_REVIEW_OF_8F86DAB_FAST_TRACK.md`. It independently verdicts the `8f86dab` FastTrack candidate as Overall Art FAIL, Technical FAIL, Integration RESEARCH-ONLY.
- Candidate `/Game/VFX/SonatFlow/Research/NS_FastTrack_UnifiedField_CrestRibbon_Test` is a static single-valued ribbon/molehill. Anti-review measured approximately 99.962% particles below 5 cm/s, 0.52% multi-layer overhang, hard-coded color, no alpha fade, and a broken `User.ColorTexture` path.
- Rollback baseline `/Game/VFX/SonatFlow/Research/NS_Scratch_UnifiedField_CrestRibbon` remains available. No production asset has been promoted.
- Native UE read-only compile inspection currently reports the candidate UpToDate with zero stack issues after a runtime compile. This does not overturn the anti-review's cold-load/packaging findings.
- The previous Forge writer mutation path is blocked by stale/unapproved `analysis_id`. Do not attempt further mutation until a fresh approved writer analysis is available.
- Current working tree has only untracked `work/`, which is temporary and must not be treated as evidence.

## Decision history

1. V18's six-tube/folded-current architecture failed visual review. The project moved to a unified field scratch experiment.
2. FastTrack widened the ribbon and passed local technical checks, but anti-review proved those checks were false positives because color input was trimmed, the preview black test was unlit, and motion was almost frozen.
3. Do not scalar-tune `band`, `lift`, `crestCeil`, or `SpriteSize` on the FastTrack asset. A heightfield `z=f(x,y)` cannot create the required overturning overhang or pulled tips.
4. The only accepted direction is a fresh research copy with true 3D Lagrangian/curl advection, restored color texture sampling, real alpha fade, cleanup of unused collision/grid parameters, and Git-tracked evidence.

## Next action

1. Read `AGENTS.md`, `00_REFERENCE_MAP_READ_FIRST.md`, the Playbook router `D:\03_TechArt\VFXForge-Suite\playbook\00. Meta\EFFECT_RECIPE_INDEX.json`, and the anti-pattern ledger `C:\Users\ADMIN\.gemini\config\skills\vfx-reference-art-qc\knowledge\verified-techniques.json` before authoring the new Niagara graph.
2. Create a written integration brief and a new copy-only research asset. Preserve both existing assets as rollback references.
3. Implement the smallest verifiable 3D curl-advection prototype without material/texture/mesh swaps. Validate neutral-grey side/front first, then inspect compiled HLSL to ensure `User.ColorTexture`, `SpawnUV`, `PhaseLife`, and alpha remain live.
4. Run full gates only after the structural prototype is visually plausible: SimCache overhang and speed, runtime black/white texture swap in lit studio, alpha fade, physics lint, neutral-grey/color captures, flow, and standalone performance.

## Sources

- Repo: `E:\FX Art Insane\serenity-niagara-fluids-ue59`
- Anti-review: `E:\FX Art Insane\serenity-niagara-fluids-ue59\09_ANTI_REVIEW_OF_8F86DAB_FAST_TRACK.md`
- FastTrack report: `E:\FX Art Insane\serenity-niagara-fluids-ue59\08_ANTI_REVIEW_FAST_TRACK_COPY.md`
- Goal brief: `E:\FX Art Insane\serenity-niagara-fluids-ue59\FAST_TRACK_GOAL.md`
- Positive reference map: `E:\FX Art Insane\serenity-niagara-fluids-ue59\00_REFERENCE_MAP_READ_FIRST.md`
- Source thread: current Codex chat. No material history gap for the anti-review or current branch.

## Starter prompt

Read `E:\FX Art Insane\serenity-niagara-fluids-ue59\HANDOFF.md`. Verify the branch, HEAD, and anti-review facts needed for the next action. Then read `AGENTS.md`, the reference map, Playbook router, and anti-pattern ledger, and continue from **Next action**. Keep UE 5.9.0-61469031, branch `ue59-handoff`, one writer, research-only copies, and do not mutate FastTrack until a fresh approved writer analysis exists.
