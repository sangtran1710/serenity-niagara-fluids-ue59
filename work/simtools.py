import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if 'simcache' in t['name'].lower() or 'audit' in t['name'].lower(): print(t['name'],json.dumps(t.get('input_schema',{}),indent=2)[:12000])
