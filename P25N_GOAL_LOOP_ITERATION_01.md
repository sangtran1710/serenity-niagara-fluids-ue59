# P25N Goal Loop - Iteration 01

Applied the first autonomous tuning iteration to E2 update dynamics.

- Curl clamp reduced from `7.2` to `6.2`.
- Shared glide reduced from `0.55 / 4.2` to `0.44 / 3.4`.
- Curl contribution reduced from `0.28..1.00` to `0.24..0.85`.
- All seven regenerated HLSL files passed the local physics lint.
- Niagara compile remained healthy with zero compile errors.
- Active deterministic capture stayed edge-clean and visible.
- Optical speed remained `74.32 px/s`, so the optical-flow gate is still above the `66 px/s` maximum.

This iteration did not pass Stage 1. The next loop must target the dominant E1/E2 seam and cavitation failures rather than claim progress from compile success alone.
