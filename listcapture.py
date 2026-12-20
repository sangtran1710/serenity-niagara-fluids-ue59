import json
x=json.load(open('niagara_describe.json')); d=json.loads(x['result']['content'][0]['text']);
for t in d['tools']:
 n=t['name']; desc=t.get('description','')
 if any(k in (n+' '+desc).lower() for k in ['capture','render','preview','simcache','compile','stack_issue']): print(n, '::',desc[:180])
