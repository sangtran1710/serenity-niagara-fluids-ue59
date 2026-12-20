import json
j=json.load(open('inspect_niagara_systemschema.json')); t=json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
 if x['name']=='inspect_niagara_system': print(json.dumps(x,indent=2))
