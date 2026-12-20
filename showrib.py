import json
j=json.load(open('ribprops.json')); t=json.loads(j['result']['content'][0]['text'])
for e in t['emitters']:
 for r in e['renderers']:
  if 'Ribbon' in r['class']:
   print(r['index'])
   for p in r['properties']: print(p['name'],'=',p.get('value'))
