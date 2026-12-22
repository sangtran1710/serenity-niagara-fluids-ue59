import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in j['tools']:
 if any(k in t['name'] for k in ['analysis','knowledge']): print(t['name'],json.dumps(t['input_schema'],indent=2))
