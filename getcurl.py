import json
x=json.load(open('p25_inspect.json')); d=x['result']['structuredContent']
for e in d['emitters']:
 if 'Curl' in e['name']: print(json.dumps(e,indent=2)[:3000])
