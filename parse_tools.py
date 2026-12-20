import json
x=json.load(open('niag.txt')); t=json.loads(x['result']['content'][0]['text'])
for z in t['tools']:
 if any(k in z['name'].lower() for k in ['material','capture','inspect_niagara_system','create_niagara_scratch','set_niagara_renderer','deterministic']):
  print(z['name'],z['description'][:220]); print(z['input_schema'].get('properties',{}).keys())
