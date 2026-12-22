import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for n in ['get_niagara_stack_issues','validate_niagara_system_dependencies']:
 t=next(x for x in j['tools'] if x['name']==n); print(n,json.dumps(t['input_schema'],indent=2))
