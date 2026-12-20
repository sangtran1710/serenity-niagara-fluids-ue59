import json
for d in ['Fresh_1x1_Active','Fresh_3x4_Active']:
 j=json.load(open('Deliverables/Carrier_Validation/'+d+'/CaptureManifest.json'));f=j['frames']; print(d, f[0]['mean_luma'],f[0]['active_coverage'],max(x['max_edge_touch_ratio'] for x in f),f[-1]['timestamp_s']-f[0]['timestamp_s'])
