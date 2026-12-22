import json,pathlib
j=json.loads(pathlib.Path('work/verify08_spawn300.out').read_text(errors='ignore')); d=json.loads(j['result']['content'][0]['text']); pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07/runtime_contract_spawn300_latest.json').write_text(json.dumps(d,indent=2),encoding='utf-8')
