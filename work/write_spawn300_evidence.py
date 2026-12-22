import json,pathlib
out=pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07')
def ex(p):
 j=json.loads(pathlib.Path(p).read_text(errors='ignore'));return json.loads(j['result']['content'][0]['text'])
(out/'simcache_spawn300_latest.json').write_text(json.dumps(ex('work/probe08_spawn300.out'),indent=2),encoding='utf-8')
(out/'spawn_rate_300_result.json').write_text(json.dumps(ex('work/set_clean_spawn300.out'),indent=2),encoding='utf-8')
