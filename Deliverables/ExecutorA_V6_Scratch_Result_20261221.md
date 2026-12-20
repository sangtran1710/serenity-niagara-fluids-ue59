# Executor A V6 Scratch Result — 2026-12-21

## Scope
Scratch-only `/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV6` in UE 5.9. No master assets, commit, or push changed.

## Structural attempt
Fresh CPU emitters with filled 3D deterministic distributions were created. Ground used layered x/y/z bed sampling. Hero used a curved centerline with volumetric offsets and a camera-ward tip. One Scratch Pad HLSL module was used per emitter.

## Evidence
- `Deliverables/V6_Isolated_3x4/frame_0000.png`
- Existing V6 deterministic capture manifest in same directory
- `v6_build.py`, `v6_build2.py`, `fixhero2.py`

## Verdict
FAIL. Direct frame inspection still shows central white glare, a thin diagonal line, and a detached dot against black. The intended dense ground carrier and filled curl are not readable. The material/renderer/stack state is still inherited and overexposed, and the filled HLSL representation is not appearing as a coherent granular medium in the capture. This remains a representation/renderer integration failure. Stop scalar tuning. Further work requires an explicit renderer/material isolation and a verified particle spawn/stack path before another visual attempt.
