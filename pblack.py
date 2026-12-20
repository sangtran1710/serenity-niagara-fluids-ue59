import json
for d in ['Fresh_1x1','Fresh_3x4']:
 j=json.load(open('Deliverables/Carrier_Validation/'+d+'/CaptureManifest.json')); print(d,j.get('summary_metrics')); print(j['frames'][0])
