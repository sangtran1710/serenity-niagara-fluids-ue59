import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for n in ['set_niagara_emitter_simulation','set_niagara_emitter_local_space','set_niagara_preview_simulation','restart_system']:
 t=next(x for x in j['tools'] if x['name']==n); print(n,json.dumps(t['input_schema'],indent=2))
