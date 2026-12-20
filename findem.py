import json
j=json.load(open('niagara_tools.json')); d=json.loads(j['result']['content'][0]['text'])
for t in d['tools']:
 if 'emitter' in t['name'] and ('enable' in t['name'] or 'disable' in t['name'] or 'simulation' in t['name']): print(t['name'],t['description'][:500])
