import json
s=json.load(open('work/inspect08_current.out'))
for e in s['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  print('found')
  for st in e.get('stages',[]): print(st['stage'],st.get('modules'))
