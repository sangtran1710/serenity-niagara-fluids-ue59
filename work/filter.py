import json,requests
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if any(k in t['name'].lower() for k in ['duplicate','copy','clone','create_niagara_system','assemble']):
  print('\n'+t['name']); print(json.dumps(t.get('input_schema',{}),ensure_ascii=True,indent=2))
