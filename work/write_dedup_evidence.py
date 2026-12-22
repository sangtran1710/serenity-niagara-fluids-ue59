import json,pathlib
out=pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07');
def extract(path):
 j=json.loads(pathlib.Path(path).read_text(errors='ignore')); return json.loads(j['result']['content'][0]['text'])
for src,name in [('work/probe08_dedup.out','simcache_dedup_latest.json'),('work/verify08_single_contract.out','runtime_contract_dedup_latest.json')]:
 (out/name).write_text(json.dumps(extract(src),indent=2),encoding='utf-8')
(out/'compile_dedup_latest.txt').write_text(pathlib.Path('work/compile_diag_dedup.out').read_text(errors='ignore'),encoding='utf-8')
(out/'clean_stack_modules_latest.txt').write_text(pathlib.Path('work/list_clean_all_dedup.out').read_text(errors='ignore'),encoding='utf-8')
