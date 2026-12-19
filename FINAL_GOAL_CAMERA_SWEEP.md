# Final Delivery Goal - Camera Sweep Evidence

A controlled camera sweep was performed against the unchanged P25N simulation.

| FOV | X | Flow px/s | Active coverage | Edge clean |
|---:|---:|---:|---:|---|
| 80 | -450 | 60.58 | 9.56% | true |
| 80 | -400 | 69.99 | 12.80% | true |
| 76 | -450 | 66.94 | 11.02% | true |
| 78 | -425 | 66.46 | 11.80% | true |
| 82 | -400 | 65.80 | 11.91% | true |

The `82/-400` candidate is the best measured headroom candidate for the optical-flow gate, but the active coverage remains smaller than the current art framing target. It is retained as evidence and is not promoted to the final camera yet. SimCache seam and cavitation remain independent Stage 1 blockers.
