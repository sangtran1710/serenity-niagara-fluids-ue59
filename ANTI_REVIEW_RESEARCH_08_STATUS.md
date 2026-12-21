# Serenity UE59 Research_08 Anti-Review Report

Date: 2026-12-21
Branch: `ue59-handoff`
UE: `5.9.0-61469031`

## Current commits

- `1af8b9c` Research_08 clean-emitter baseline and SimCache evidence
- `911510d` HLSL crash diagnostics
- `12e0859` fresh update scratch-pad evidence
- `edb96b7` fresh update compile attempt evidence
- `b4c8d7f` this report and tooling rollback

## Gate status

| Gate | Status | Evidence |
|---|---|---|
| Research-only copy | PASS | Research_08 exists. Research_06 and FastTrack preserved |
| Stock Grid3D runtime motion | PASS | `work/probe08_simple.out`, Grid3D and advected emitters have non-zero speed |
| Overhang / multi-layer audit | PASS | Research_08 probe reports multi-layer overhang ratio about 0.71 |
| Compile baseline | PASS at checkpoint | `1af8b9c` saved clean stock-backed Research_08 |
| CurlVeils full 3D curl update | FAIL | Fresh update HLSL causes UE graph crash during custom HLSL mutation |
| ColorTexture black/white contract | FAIL | No fresh Research_08 proof after clean emitter rewrite |
| Alpha fade 2.5–3.5 s | FAIL | Not revalidated on Research_08 clean emitter |
| Neutral-grey / color visual match | FAIL | No new approved captures |
| SimCache speed/overhang/fade for final curl | FAIL | Stock baseline only, final curl not proven |
| Performance >=60 FPS, no >50 ms hitch | UNVERIFIED | No final runtime performance capture |
| Warning-free cold load | FAIL | Plugin build has existing deprecated `GetSpawnInfo` warning, and curl tooling crash remains |

## Tooling blocker

`SetScratchPadCustomHlsl` reaches an invalid Niagara graph/pin state and UE asserts at `EdGraphPin.h:467` with `OwningNode`. An attempted guard was reverted because `UEdGraphPin::OwningNode` is private in UE 5.9 and the patch did not compile. The asset checkpoint remains intact.

## Anti-review pull/check instructions

```powershell
git checkout ue59-handoff
git pull
git log --oneline -8
```

Open `/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08` in UE 5.9. Check the stock Grid3D emitters and inspect `work/probe08_simple.out`. Do not mark the goal complete. Reproduce the blocker only on a research copy. FastTrack and Research_06 are rollback references.
