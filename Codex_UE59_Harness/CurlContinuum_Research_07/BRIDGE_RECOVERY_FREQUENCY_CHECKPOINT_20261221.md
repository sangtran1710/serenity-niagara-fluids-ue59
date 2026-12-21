# Research_08 Bridge Recovery and Frequency Candidate Checkpoint

Date: 2026-12-21
Branch: `ue59-handoff`
Checkpoint before this report: `bcfe06a`

## Verified state

- UE 5.9 project was relaunched with `SerenityFlowUE59.uproject` and the P25 research studio map.
- VFXForge MCP `127.0.0.1:19090` and standard UE MCP `127.0.0.1:8000` were live during the recovery window.
- `NS_CurlContinuum_Research_08` resolved through VFXForge at `/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08`.
- Forced Niagara compile passed with `compile_healthy=true`, all five reported scripts `NCS_UpToDate`, zero compile errors, and zero compile warnings. The stack audit retained one informational SampleTexture note.

## Saved control

The saved 24000-particle control remains the research-only baseline. The latest authoritative probe reports speed p50/p90 `50.64598 / 65.03516 cm/s`, overhang `0.4444`, heightfield-collapse warning `false`, and cavitation tearing still `true`. Optical flow remains unmeasured in the authoritative probe. This is a failed SimCache gate because cavitation is unresolved.

## Frequency_012 candidate

Approved analysis `analysis-DAC6D5E64539F9B3E713FC9F26DAA502` changed only the spatial phase scalar in `SP_CurlCleanUpdateFresh` from `0.015` to `0.012`. The live HLSL edit compiled successfully with `save_asset=false` and left the package dirty in memory. No candidate SimCache probe was completed in this checkpoint. The candidate was not saved and is not presented as an improvement or pass.

## Remaining gates

Cavitation, fade timing, neutral-grey direct visual match, color/flow and optical-flow evidence, authoritative performance and hitch audit, warning-free cold load, and final valid Niagara image/video evidence remain incomplete. FastTrack and Research_06 were not modified.

## Evidence

- `work/compile_after_bridge_recovery.out`
- `work/probe08_after_bridge_recovery3.out`
- `work/create_frequency_analysis.out`
- `work/approve_frequency_analysis.out`
- `work/set_frequency_012.out`

This checkpoint is intentionally incomplete and does not mark the goal complete.
