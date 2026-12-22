import json
w=json.load(open('work/inspect_current_wrapper.out'))
t=json.loads(w['result']['content'][0]['text'])
for e in t['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  print('emitter',e.get('instance_path'))
  for st in e.get('stages',[]):
   if st['stage'] in ('ParticleSpawn','ParticleUpdate','EmitterUpdate'):
    print(st['stage'],[(m.get('function_name'),m.get('enabled')) for m in st.get('modules',[])])
