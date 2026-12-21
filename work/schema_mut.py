import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for n in ['add_niagara_module','set_niagara_module_enabled']:
 for t in x['tools']:
  if t['name']==n: print(n,json.dumps(t,indent=2)[:10000])
