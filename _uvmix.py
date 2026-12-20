from pathlib import Path
p=Path('Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py'); s=p.read_text(encoding='utf-8')
s=s.replace('OutSpawnUV = clamp((p_xy + float2(Hx, Hy)) / float2(2.0 * Hx, 2.0 * Hy), float2(0.015, 0.015), float2(0.985, 0.985));','OutSpawnUV = lerp(clamp((p_xy + float2(Hx, Hy)) / float2(2.0 * Hx, 2.0 * Hy), float2(0.015, 0.015), float2(0.985, 0.985)), ev_uv, 0.15);')
p.write_text(s,encoding='utf-8'); exec(compile(Path('regen_p25n.py').read_text(encoding='utf-8'),'regen_p25n.py','exec'))
