import json
j=json.load(open('work/read_playbook_binding.out',encoding='utf8'))
t=json.loads(j['result']['content'][0]['text'])
print([d['source_id'] for d in t['documents']])
