from pathlib import Path
p=Path('Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py'); s=p.read_text(encoding='utf-8').replace('clamp(17.50 + (_dune_macro + _mound_swell) * _w_edge, 7.0, 34.5)','clamp(20.0 + (_dune_macro + _mound_swell) * _w_edge, 7.0, 38.0)'); p.write_text(s,encoding='utf-8'); exec(compile(Path('regen_p25n.py').read_text(encoding='utf-8'),'regen_p25n.py','exec'))
