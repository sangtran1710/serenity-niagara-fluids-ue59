import json
s=json.load(open('work/inspect08full.out'))
for e in s['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  for st in e['stages']:
   if st['stage']=='ParticleUpdate':
    print(json.dumps(st,indent=2))
