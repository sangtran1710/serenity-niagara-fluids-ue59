import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
 if x['name']=='get_niagara_renderer_properties': print(json.dumps(x,indent=2))
