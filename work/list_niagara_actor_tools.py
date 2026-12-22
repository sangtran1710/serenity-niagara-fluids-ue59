import json
x=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in x['tools']:
 if 'component' in t['name'].lower() or 'actor' in t['name'].lower(): print(t['name'],t.get('description','')[:180])
