import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in j['tools']:
 if t['name'] in ['set_niagara_parameter','activate_system','set_niagara_component_parameter','set_niagara_user_parameter_default']:
  print(t['name'],json.dumps(t['input_schema'],indent=2))
