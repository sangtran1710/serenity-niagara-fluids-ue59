import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for name in ['create_niagara_emitter','add_niagara_renderer','set_niagara_module_input','set_niagara_module_input_source','set_niagara_renderer_property']:
 for x in t['tools']:
  if x['name']==name: print('\n'+name+'\n'+json.dumps(x,indent=2))
