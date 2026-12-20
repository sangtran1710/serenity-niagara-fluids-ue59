import sys,json
from pathlib import Path
sys.path.insert(0,'Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts')
import p25n_hlsl
out=Path('Deliverables/UE59_Serenity_P25N_HLSL'); out.mkdir(exist_ok=True)
mods={'ground_init.hlsl':p25n_hlsl.build_hlsl_ground_init_p25n(),'ground_dynamics.hlsl':p25n_hlsl.build_hlsl_ground_dynamics_p25n(),'ground_thin.hlsl':p25n_hlsl.build_hlsl_ground_thin_p25n(),'ground_pigment.hlsl':p25n_hlsl.build_hlsl_ground_pigment_p25n(),'applycolor.hlsl':p25n_hlsl.build_hlsl_applycolor_p25n(),'veil_spawn.hlsl':p25n_hlsl.build_hlsl_veil_spawn_p25n(),'veil_update.hlsl':p25n_hlsl.build_hlsl_veil_update_p25n()}
for n,t in mods.items():(out/n).write_text(t.replace(chr(8212),'-').replace(chr(8211),'-'), encoding='utf-8')
print(json.dumps({k:len(v) for k,v in mods.items()}))



