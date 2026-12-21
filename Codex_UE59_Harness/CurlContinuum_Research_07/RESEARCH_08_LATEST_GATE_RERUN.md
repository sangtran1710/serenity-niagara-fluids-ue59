# Research_08 latest gate rerun

Live UE 5.9 MCP rerun on branch `ue59-handoff` recorded in `research08_latest_gate_rerun.json`.

- Runtime continuity passed with ratio `1.0` and median trajectory error `0.1535 cm`.
- Pure black `User.ColorTexture` zero-lift failed. Maximum SimCache RGB was `1.9961`, rendered HDR maximum was `1.9648`. White contrast passed.
- Clean emitter had `295` particles, speed p50/p90 `49.65/59.26 cm/s`, and multi-layer overhang ratio `0.6961`.
- Heightfield collapse warning stayed false. Cavitation tearing remained true.
- Seam color contract remained fail with worst p90 CIE DE2000 `46.52`. Optical flow was not measured.

This is an honest incomplete checkpoint. No asset mutation was made during this rerun.
