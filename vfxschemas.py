import json
j=json.load(open('VFXReview_describe.json')); t=json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
 if x['name'] in ['audit_vfx_budget','validate_niagara_readiness','record_vfx_art_review','verify_niagara_runtime_contracts']:
  print(x['name']); print(json.dumps(x['input_schema'],indent=2))
