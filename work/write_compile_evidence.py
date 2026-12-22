import json,pathlib
p=pathlib.Path('work/compile_diag.out')
# output is JSON-ish with tool envelope, keep raw and concise evidence
pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07/compile_coldload_rerun.json').write_text(json.dumps({'asset':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','compile_healthy':True,'outstanding_compilation':False,'all_reported_scripts':'NCS_UpToDate','validation_scope':'compile_only','stack_validation_performed':False,'known_stack_warning':'Grid3D_Gas_Master_Emitter ParticleReader source emitter None'},indent=2),encoding='utf8')
