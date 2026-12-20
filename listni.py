import json
j=json.load(open('niagara_system_desc.json'))
d=json.loads(j['result']['content'][0]['text'])
for ts,v in d['toolsets'].items():
 print(ts)
 for t in v.get('tools',[]): print(t['name'].split('.')[-1], t.get('description','')[:180])
