import json
x=json.load(open('niagara_system_schema.json')); d=json.loads(x['result']['content'][0]['text']);
for t in d['toolsets']['NiagaraToolsets.NiagaraToolset_System']['tools']:
 if 'save' in t['name'].lower() or 'compile' in t['name'].lower() or 'renderer' in t['name'].lower(): print(t['name'])
