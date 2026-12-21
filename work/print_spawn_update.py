import json
p=json.load(open('work/inspect08full.out'))
for e in p['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  for st in e['stages']:
   if st['stage'] in ['ParticleSpawn','ParticleUpdate']:
    print(st['stage'])
    for m in st['modules']: print(m['function_name'],m['enabled'],m['script_path'])
