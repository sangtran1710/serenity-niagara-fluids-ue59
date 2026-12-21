import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if 'hlsl' in t['name'].lower() or 'scratch' in t['name'].lower() or 'custom' in t['name'].lower(): print(t['name'],json.dumps(t.get('input_schema',{}),indent=2))
