import json
for f in ['work/deterministic_capture_world.out','work/deterministic_capture_world_after_params.out']:
 try:
  j=json.load(open(f)); t=j['result']['content'][0]['text']; x=json.loads(t); print(f,x.get('summary_metrics'))
 except Exception as e: print(e)
