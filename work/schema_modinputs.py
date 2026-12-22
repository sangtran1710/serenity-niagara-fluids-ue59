import json
x=json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'];d=json.loads(x)
for t in d['tools']:
 if t['name']=='get_niagara_module_inputs': print(json.dumps(t,indent=2))
