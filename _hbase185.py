from pathlib import Path
p=Path('Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py'); s=p.read_text(encoding='utf-8').replace('clamp(19.0 + (_dune_macro + _mound_swell) * _w_edge, 7.0, 36.0)','clamp(18.5 + (_dune_macro + _mound_swell) * _w_edge, 7.0, 35.0)'); p.write_text(s,encoding='utf-8'); exec(compile(Path('regen_p25n.py').read_text(encoding='utf-8'),'regen_p25n.py','exec'))
