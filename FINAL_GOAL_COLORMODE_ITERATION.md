# FINAL GOAL ColorMode and Black Contract Iteration

Parameter sweep tested `User.ColorMode` values `1.4`, `1.6`, `1.7`, `1.75`, and `1.8`.

- Best seam result was `ColorMode=1.75`, with seam P90 `14.331` before black-floor correction.
- `ColorMode=1.8` was worse at `14.467`.
- `ColorMode=1.75` was saved persistently.
- Explicit ApplyColor pure-black floor reduced runtime contract `max_simcache_black_rgb` from `0.2225` to `0.0`.
- LiveSwap continuity remained `1.0` and runtime contracts passed.
- Post-fix seam was `14.668`, still far above the final Stage 1 target.
- Occupancy empty fraction remained approximately `44.32%`.

Decision

Keep `ColorMode=1.75` and the explicit black floor. Continue Stage 1 work on seam and occupancy.
