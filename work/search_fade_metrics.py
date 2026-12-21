import json
for f in ['work/probe08_checkpoint.out','work/probe08_24000_final.out','work/runtime_contract_checkpoint.out']:
 try:
  raw=open(f,encoding='utf-8').read(); start=raw.find('{'); o=json.loads(raw[start:]); txt=json.dumps(o)
  print(f, [k for k in ['fade','alpha','lifetime','age','opacity'] if k.lower() in txt.lower()])
  for k in ['fade','alpha','lifetime','age','opacity']:
   if k in txt.lower(): print(k,txt.lower().find(k))
 except Exception as e: print(e)
