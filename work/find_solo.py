import json
j=json.load(open('work/desc_NiagaraToolsets.out')); t=j['result']['content'][0]['text']; d=json.loads(t)
for k,v in d['toolsets'].items():
 for x in v.get('tools',[]):
  if any(s in x['name'].lower()+x['description'].lower() for s in ['solo','tick','activate','setvariable']): print(k,x['name'],x['description'][:180],json.dumps(x.get('inputSchema'),indent=2)[:1500])
