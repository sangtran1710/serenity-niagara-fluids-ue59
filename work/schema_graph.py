import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if t['name']=='inspect_niagara_script_graph': print(json.dumps(t,indent=2)[:12000])
