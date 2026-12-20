import json
x=json.load(open('niagara_system_desc.json')); t=json.loads(x['result']['content'][0]['text']);
for n in t['toolsets']['NiagaraToolsets.NiagaraToolset_System']['tools']: print(n['name'])
