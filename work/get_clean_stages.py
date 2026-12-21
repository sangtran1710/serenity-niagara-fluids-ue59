import json
s=json.loads(open('work/inspect08_current.out').read())
for e in s['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  for st in e['stages']:
   if st['stage'] in ['ParticleSpawn','ParticleUpdate']: print(st['stage'],json.dumps(st['modules'],indent=2))
