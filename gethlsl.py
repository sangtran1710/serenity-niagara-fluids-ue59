import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
 if x['name']=='set_niagara_scratch_pad_custom_hlsl': print(json.dumps(x,indent=2))
