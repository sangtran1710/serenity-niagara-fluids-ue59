import json
x=json.load(open('p25_inspect.json')); d=x['result']['structuredContent']
for e in d['emitters']:
 if 'Curl' in e['name'] or 'Veil' in e['name']:
  print('EMITTER',e['name'],'mode',e['sim_target'], 'renderers',e.get('renderers'))
  for st in e['stages']:
   print('STAGE',st['stage'])
   for m in st.get('modules',[]): print(m.get('function_name'),m.get('script_path'))
