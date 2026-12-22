import json
j=json.loads(json.load(open('work/niagara_desc.json'))['result']['content'][0]['text'])
for t in j['tools']:
 if t['name'] in ['niagara_deterministic_capture','capture_niagara_input_guard','probe_niagara_simcache','compile_niagara_system']:
  print(t['name'],json.dumps(t,indent=2)[:3000])

