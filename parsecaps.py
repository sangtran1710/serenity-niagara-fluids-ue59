import json
for d in ['Main_Carrier_Test','Baseline_3x4','Baseline_Side']:
 j=json.load(open('Deliverables/'+d+'/CaptureManifest.json')); print(d,list(j.keys())); print('summary',j.get('summary_metrics')); print('frame0',j['frames'][0])
