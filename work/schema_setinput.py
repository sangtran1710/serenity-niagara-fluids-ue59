import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if t['name']=='set_niagara_module_input': print(json.dumps(t,indent=2)[:10000])
