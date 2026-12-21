from pathlib import Path
p=Path('ANTI_REVIEW_RESEARCH_08_STATUS.md')
with p.open('a',encoding='utf-8') as f:
 f.write('\n\n## UE MCP port split after restart (2026-12-21)\n')
 f.write('- After the editor restart, the standard Unreal MCP server is reachable at `http://127.0.0.1:8000/mcp` and reports UE `5.9.0-61469031`. The VFXForge bridge at `127.0.0.1:19090` did not reopen.\n')
 f.write('- Port 8000 Python diagnostics confirmed the active editor world was `/Temp/Untitled_1`, not the studio map, and a spawned NiagaraActor component remained inactive with actor/component tick disabled. The attempted tick-enable script found no persistent `Research08_CaptureActor` after map reload. This explains why the active-world capture metrics were dominated by the studio grid and cannot certify visual flow.\n')
 f.write('- This is recorded as a tooling/world-context blocker with evidence in `work/test_ports.py`, `work/load_studio_map_8000.out`, `work/inspect_world_8000.out`, and the complete capture PNG sequence. The saved Research_08 asset was not changed by this diagnostic path.\n')
