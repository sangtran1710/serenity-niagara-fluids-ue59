import json
x=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in x['tools']:
 if any(k in t['name'].lower() for k in ['performance','compile','warning','capture','simcache']): print(t['name'])
