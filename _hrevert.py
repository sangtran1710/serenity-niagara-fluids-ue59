from pathlib import Path
p=Path('Codex_UE59_HLSL.tmp')
q=Path('Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts/p25n_hlsl.py'); s=q.read_text(encoding='utf-8')
import re
s=re.sub(r'clamp\(18\.5 \+ \(_dune_macro \+ _mound_swell\) \* _w_edge, 7\.0, 35\.0\)','clamp(17.50 + (_dune_macro + _mound_swell) * _w_edge, 7.0, 34.5)',s)
q.write_text(s,encoding='utf-8'); exec(compile(Path('regen_p25n.py').read_text(encoding='utf-8'),'regen_p25n.py','exec'))
