import json
x=json.load(open('work/niagara_desc.json'))['result']['content'][0]['text']; d=json.loads(x)
for t in d['tools']:
 if t['name']=='compile_niagara_system': print(json.dumps(t,indent=2))
