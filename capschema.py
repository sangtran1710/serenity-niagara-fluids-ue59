import json
x=json.load(open('niagara_describe.json')); d=json.loads(x['result']['content'][0]['text']);
for n in ['niagara_deterministic_capture','probe_niagara_simcache','validate_niagara_stack']:
 q=next(t for t in d['tools'] if t['name']==n); print('\n'+n); print(json.dumps(q['input_schema'],indent=2)[:12000])
