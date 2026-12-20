import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
 if x['name'] in ['create_niagara_system','create_niagara_emitter','add_niagara_renderer','add_niagara_module']:
  print('\n',x['name'],json.dumps(x,indent=2))
