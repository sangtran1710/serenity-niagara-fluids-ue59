import json
x=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in x['tools']:
 if t['name']=='compile_niagara_system': print(json.dumps(t,indent=2))
