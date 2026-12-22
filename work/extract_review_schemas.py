import json
j=json.load(open('work/describe_vfxreview.out'))
t=json.loads(j['result']['content'][0]['text'])['tools']
for x in t:
 if x['name'] in ['begin_vfx_review_session','capture_vfx_review_sequence','capture_vfx_frame','end_vfx_review_session','get_niagara_compile_diagnostics','start_vfx_review_sweep','analyze_niagara_bounds']:
  print('\n###',x['name']); print(json.dumps(x,indent=2))
