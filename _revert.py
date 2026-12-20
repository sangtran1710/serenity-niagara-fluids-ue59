from pathlib import Path
p=Path('Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py'); s=p.read_text(encoding='utf-8').replace('float3 vel_new = lerp(VelIn, 0.80 * u, 1.0 - exp(-7.8 * dt));','float3 vel_new = lerp(VelIn, u, 1.0 - exp(-7.8 * dt));'); p.write_text(s,encoding='utf-8'); exec(compile(Path('regen_p25n.py').read_text(encoding='utf-8'),'regen_p25n.py','exec'))
