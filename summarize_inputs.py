import json
for fn in ['h2_spawn_inputs.json','h2_update_inputs.json']:
 j=json.load(open(fn)); t=json.loads(j['result']['content'][0]['text'])
 print('\n',fn)
 for st in t['emitters'][0]['stages']:
  for m in st['modules']:
   print(st['stage'],m['function_name'])
   for i in m.get('inputs',[]):
    if i['is_module_input'] or i['name'] in ['Particles.Position','Particles.SpriteSize','Particles.Color','Particles.UniqueID','Particles.NormalizedAge','Particles.Lifetime','Particles.Velocity']:
     print(' ',i['name'],i['write_type'],i.get('source'),i.get('value'))
