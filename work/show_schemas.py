import json
x=json.load(open('work/niagara_desc.json'))['result']['content'][0]['text']; d=json.loads(x)
for n in ['replace_niagara_module','remove_niagara_module','inspect_niagara_stack']:
 for t in d['tools']:
  if t['name']==n: print(json.dumps(t,indent=2))
