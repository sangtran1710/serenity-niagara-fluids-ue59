import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if 'copy' in t['name'].lower() or 'duplicate' in t['name'].lower(): print(t['name'],t.get('description'))
