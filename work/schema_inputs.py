import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if t['name']=='get_niagara_module_inputs': print(json.dumps(t,indent=2))
