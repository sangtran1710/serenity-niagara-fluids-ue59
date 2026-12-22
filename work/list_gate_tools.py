import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in j['tools']:
 if 'gate' in t['name'] or 'visual' in t['name'] or 'research' in t['name']:
  print(t['name'])
