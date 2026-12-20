import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
 if 'ribbon' in x['name'].lower(): print(x['name'],json.dumps(x.get('input_schema',{}),indent=2))
