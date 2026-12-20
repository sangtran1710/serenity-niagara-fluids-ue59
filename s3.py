import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
 if x['name'] in ['clone_niagara_emitter_instance','copy_niagara_emitter_instance_between_systems','add_niagara_emitter']:
  print('\n',x['name'],json.dumps(x,indent=2))
