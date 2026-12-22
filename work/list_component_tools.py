import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in j['tools']:
 if any(k in t['name'] for k in ['component','tick','activate','parameter']): print(t['name'])
