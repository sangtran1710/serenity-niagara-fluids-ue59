import json
j=json.load(open('work/read_playbook_binding.out',encoding='utf8'))
open('work/read_playbook_binding_excerpt.txt','w',encoding='utf8').write(j['result']['content'][0]['text'][:12000])
