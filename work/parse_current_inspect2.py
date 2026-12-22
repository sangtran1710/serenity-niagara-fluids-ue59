import json
text=open('work/inspect08_current.out',encoding='utf8').read(); j=json.loads(text)
for e in j['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  print('emitter',e.get('instance_path'))
  for st in e.get('stages',[]):
   if st['stage'] in ('ParticleSpawn','ParticleUpdate','EmitterUpdate'):
    print(st['stage'],[(m.get('function_name'),m.get('enabled')) for m in st.get('modules',[])])
