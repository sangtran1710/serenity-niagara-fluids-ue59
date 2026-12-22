import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for n in ['audit_niagara_simulation','audit_niagara_system_checklist','begin_niagara_small_bake','begin_niagara_gpu_sim_cache','poll_niagara_simulation_audit']:
 t=next(x for x in j['tools'] if x['name']==n); print(n, t['description'][:300], json.dumps(t['input_schema'],indent=2)[:4000])
