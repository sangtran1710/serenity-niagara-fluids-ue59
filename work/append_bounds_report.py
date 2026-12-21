from pathlib import Path
p=Path('ANTI_REVIEW_RESEARCH_08_STATUS.md')
with p.open('a',encoding='utf-8') as f:
 f.write('\n\n## Fixed-bounds visibility A/B (2026-12-21)\n')
 f.write('- Approved analysis `analysis-10EE5B7F484BFC074B7B51BC86BFD846` tested only Clean emitter fixed bounds in memory. Candidate box was `(-160,-160,-20)` to `(160,160,220)`, `save_asset=false`, with no graph/resource/renderer/particle edits.\n')
 f.write('- Candidate compiled cleanly and reported `system_fixed_bounds_enabled=true`, GPU script `NCS_UpToDate`, `system_ready_to_run=true`. Re-capture metrics were unchanged from the active-world control: mean luma `0.02078`, coverage `0.82695`, optical speed about `0.34 px/s`. The representative PNG remained studio grid only.\n')
 f.write('- The bounds hypothesis was rejected. No candidate was saved. Restarting the editor discarded the in-memory bounds change, preserving the saved Research_08 control.\n')
 f.write('- After restart, the MCP bridge did not reopen on `127.0.0.1:19090` during the retry window. This is a fresh live-editor tooling blocker. No further mutation or completion claim is made.\n')
