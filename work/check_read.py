import json
j=json.load(open('work/read_playbook_binding.out',encoding='utf8')); t=j['result']['content'][0]['text']; print('prod', 'NiagaraProductionPlaybook' in t); print(t[:200])
