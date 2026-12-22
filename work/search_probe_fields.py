import json
raw=open('work/probe08_after_candidate_rollback.out',encoding='utf8').read(); i=raw.find('{'); o=json.loads(raw[i:]); d=json.loads(o['result']['content'][0]['text'])
def walk(x,p=''):
 if isinstance(x,dict):
  for k,v in x.items():
   if any(q in k.lower() for q in ['age','life','color','alpha','fade']): print(p+k,repr(v)[:500])
   walk(v,p+k+'.')
 elif isinstance(x,list):
  for i,v in enumerate(x): walk(v,p+str(i)+'.')
walk(d)
