import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if t['name']=='verify_niagara_runtime_contracts': print(json.dumps(t,indent=2)[:16000])
