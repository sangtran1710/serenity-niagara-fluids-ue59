import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
 if x['name'] in ['create_niagara_scratch_pad_module','build_niagara_scratch_pad_graph']:
  print(json.dumps(x,indent=2))
