import json
x=json.load(open('niagara_system_schema.json'))
t=x['result']['content'][0]['text']; d=json.loads(t)
for k,v in d['toolsets'].items():
 for q in v.get('tools',[]): print(q['name'])
