# Native UE 5.9 3:4 baseline review

Capture: `frame_0000.png`, `1080x1440`, Straight-On camera, 30 warmup ticks, assets fully resident.

## Direct image finding
The render has a pure-black outer frame, but the active sand field is a smaller nearly square slab centered inside the portrait canvas. It does not fill the intended 3:4 composition. The front view reads as a pale, broad sheet with weak internal relief and no readable curl hierarchy or pulled tips.

## Metrics
- Four-edge clipping: clean
- Active coverage: 13.78%
- Mean luma: 0.0723
- Max RGB: 0.59375
- Optical speed: 0 for this single-frame capture
- Asset residency: fully resident

## Verdict
Baseline visual gate FAIL. The next change must establish aspect-aware bounds/framing and replace the front-facing sheet read with a real 3D formation topology.
