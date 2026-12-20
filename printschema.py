import json
x=json.load(open('niagara_system_schema.json')); d=json.loads(x['result']['content'][0]['text']);
for name in ['NiagaraToolsets.NiagaraToolset_System.CreateNiagaraSystem','NiagaraToolsets.NiagaraToolset_System.AddEmitter','NiagaraToolsets.NiagaraToolset_System.AddRenderer','NiagaraToolsets.NiagaraToolset_System.AddModule']:
 q=next(t for t in d['toolsets']['NiagaraToolsets.NiagaraToolset_System']['tools'] if t['name']==name)
 print('\n',name); print(json.dumps(q['inputSchema'],indent=2)[:10000])
