import json
j=json.load(open('work/niagara_desc.json')); text=j['result']['content'][0]['text']; j=json.loads(text)
for name in ['inspect_niagara_components','spawn_niagara_system','niagara_deterministic_capture','probe_niagara_simcache','compile_niagara_system']:
 t=next(x for x in j['tools'] if x['name']==name)
 print('\n###',name); print(json.dumps(t['input_schema'],indent=2))
