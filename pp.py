import json
x=json.load(open('ins_3.json')); t=json.loads(x['result']['content'][0]['text'])
for e in t['emitters']:
 for rr in e['renderers']:
  print(e['name']);
  for p in rr['properties']:
   if any(k in p['name'].lower() for k in ['ribbon','link','width','facing','material','subimage','cutout','bounds']): print(p['name'],p.get('value'))
