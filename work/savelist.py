import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if 'save' in t['name'].lower() or 'copy' in t['name'].lower(): print(t['name'],t.get('description'))
