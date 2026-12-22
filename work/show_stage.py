import json
p=json.load(open('work/inspect08_current.out'))
for e in p['emitters']:
 if e['name']=='Serenity_CurlVeils_Clean':
  print(json.dumps([x for x in e['stages'] if x['stage']=='ParticleUpdate'],indent=2))
