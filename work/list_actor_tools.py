import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in j['tools']:
 if 'actor' in t['name'] or 'world' in t['name']: print(t['name'],t['description'][:120])
