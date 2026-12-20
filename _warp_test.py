from pathlib import Path
p=Path('Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py'); s=p.read_text(encoding='utf-8')
s=s.replace('_vd1 * 3.20 + _vd2 * 0.35','_vd1 * 1.90 + _vd2 * 0.20').replace('(0.42 * _otap) * _orb','(0.22 * _otap) * _orb')
p.write_text(s,encoding='utf-8'); exec(compile(Path('regen_p25n.py').read_text(encoding='utf-8'),'regen_p25n.py','exec'))
