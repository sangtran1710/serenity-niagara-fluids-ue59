import json
j=json.load(open('niagara_tools.json'))
d=json.loads(j['result']['content'][0]['text'])
for t in d['tools']:
 if any(k in t['name'].lower() for k in ['capture','simcache','lint','runtime','probe']): print(t['name'], t['description'][:300])
