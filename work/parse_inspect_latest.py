import json
j=json.load(open('work/inspect_latest.json'))['result']['structuredContent']
for e in j['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  for st in e.get('stages',[]):
   if st['stage'] in ('ParticleSpawn','ParticleUpdate'):
    print(st['stage'],[(m.get('function_name'),m.get('enabled'),m.get('script_path')) for m in st.get('modules',[])])
