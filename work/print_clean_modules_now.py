import json
s=json.load(open('work/inspect08full.out'))
for e in s['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  print('EMITTER')
  for st in e['stages']:
   print(st['stage'])
   for m in st.get('modules',[]): print(m.get('module_name'),m.get('script_path'))
