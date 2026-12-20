import json
j=json.load(open('niagara_tools.json')); d=json.loads(j['result']['content'][0]['text'])
for n in ['create_niagara_scratch_pad_module','set_niagara_scratch_pad_custom_hlsl','set_niagara_module_input','set_niagara_renderer_property','save_niagara_asset']:
 t=next((x for x in d['tools'] if x['name']==n),None)
 print('\n###',n, json.dumps(t,indent=2)[:10000] if t else 'NONE')
