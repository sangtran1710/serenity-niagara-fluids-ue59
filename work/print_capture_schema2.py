import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in j['tools']:
 if t['name']=='niagara_deterministic_capture': print(json.dumps(t['input_schema'],indent=2))
