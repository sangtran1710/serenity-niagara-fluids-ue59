from pathlib import Path
p=Path('Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py'); s=p.read_text(encoding='utf-8').replace(' + float2(0.0, -0.02),',' ,'); s=s.replace('float2(2.0 * Hx, 2.0 * Hy) , float2','float2(2.0 * Hx, 2.0 * Hy), float2'); p.write_text(s,encoding='utf-8'); exec(compile(Path('regen_p25n.py').read_text(encoding='utf-8'),'regen_p25n.py','exec'))
