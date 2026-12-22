import json
raw=open('work/fade_ParticleState.out',encoding='utf-8').read()
outer=json.loads(raw)
t=json.loads(outer['result']['content'][0]['text'])
print('module',t['module_filter'])
for e in t.get('emitters',[]):
 for st in e.get('stages',[]):
  for m in st.get('modules',[]):
   for i in m.get('inputs',[]):
    if i['name'] in ('Module.Lifetime','Particles.Lifetime','Particles.Age','Module.DeltaTime') or 'Fade' in i['name'] or 'Color' in i['name']:
     print(i['name'],i.get('value'),i.get('source'),i.get('script_default_mode'),i.get('is_module_input'))
