import json
j=json.load(open('work/niagara_desc.json'))
text=j['result']['content'][0]['text'] if isinstance(j.get('result'),dict) else ''
if text: j=json.loads(text)
for t in j['tools']:
 n=t['name']
 if any(k in n for k in ['capture','actor','component','simcache','performance','compile','inspect_niagara_system','renderer_properties','spawn_niagara']):
  print(n, t['description'][:180])
