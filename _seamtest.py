from pathlib import Path
p=Path('Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py'); s=p.read_text(encoding='utf-8')
repls={'float4(0.68, 0.015, 0.015, 1.0)':'float4(0.56, 0.22, 0.22, 1.0)','float4(0.014, 0.095, 0.74, 1.0)':'float4(0.24, 0.31, 0.58, 1.0)','float4(0.018, 0.48,  0.064, 1.0)':'float4(0.22, 0.42, 0.25, 1.0)','float4(0.89,  0.83, 0.57, 1.0)':'float4(0.70, 0.66, 0.48, 1.0)'}
for a,b in repls.items(): s=s.replace(a,b)
p.write_text(s,encoding='utf-8'); exec(compile(Path('regen_p25n.py').read_text(encoding='utf-8'),'regen_p25n.py','exec'))
