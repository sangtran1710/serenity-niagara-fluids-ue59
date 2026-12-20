import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for n in ['begin_niagara_gpu_sim_cache','poll_niagara_gpu_sim_cache','probe_niagara_simcache','read_niagara_gpu_sim_cache','audit_niagara_simulation','verify_niagara_runtime_contracts']:
 for x in t['tools']:
  if x['name']==n: print('\n'+n); print(json.dumps(x,indent=2)[:12000])
