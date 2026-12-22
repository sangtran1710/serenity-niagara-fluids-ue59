import json, pathlib, datetime
root=pathlib.Path('.')
out=pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07')
out.mkdir(parents=True,exist_ok=True)
def extract(path):
 t=pathlib.Path(path).read_text(errors='ignore');
 try:
  j=json.loads(t); txt=j['result']['content'][0]['text']; return json.loads(txt)
 except Exception as e:return {'parse_error':str(e),'source':path}
for src,name in [('work/probe08_real_up.out','simcache_dynamic_curl_latest.json'),('work/verify08_current.out','runtime_contract_latest.json'),('work/compile_diag2.out','compile_and_stack_latest.txt')]:
 p=out/name
 if src.endswith('.out') and 'compile' not in src:
  p.write_text(json.dumps(extract(src),indent=2),encoding='utf-8')
 else:p.write_text(pathlib.Path(src).read_text(errors='ignore'),encoding='utf-8')
print('wrote',out)
