import json
x=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in x['tools']:
 if t['name'] in ['probe_niagara_simcache','niagara_deterministic_capture','capture_niagara_input_guard']:
  print(json.dumps(t,indent=2))
