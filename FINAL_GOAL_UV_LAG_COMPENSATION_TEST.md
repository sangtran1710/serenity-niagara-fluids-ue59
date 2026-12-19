# Analytical UV Lag Compensation Test

## Hypothesis
The SimCache Aperture Trap diagnostic suggested `spawn_uv = ev_uv - (ev_vg * tau_lag) / L_domain`. A `tau_lag` of `0.20 s` was tested on E2 spawn UV without changing physical curl forces.

## Measurements

- UV lag `0.20 s`: seam P90 `17.395`, empty occupancy `44.202%`, holes `87`, flow `74.423 px/s`
- Restored no-lag state: seam P90 `14.662`, empty occupancy `44.189%`, holes `90`, flow `80.369 px/s`

The analytical lag increased seam and reduced screen motion, so it was reverted. This diagnostic formula is not selected for the current emitter state. Runtime contracts and compile remained healthy.
