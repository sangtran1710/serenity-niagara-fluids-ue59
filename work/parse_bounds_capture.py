import json
# capture output may be truncated, parse manifest overwritten
j=json.load(open('Codex_UE59_Harness/CurlContinuum_Research_07/Captures_Research08_world_20261221/CaptureManifest.json')); fs=j['frames'];
print('frames',len(fs),'mean',sum(x['mean_luma'] for x in fs)/len(fs),'coverage',sum(x['active_coverage'] for x in fs)/len(fs),'edge',max(x['max_edge_touch_ratio'] for x in fs),'flow',sum(x['optical_speed_p50_px_per_sec'] for x in fs)/len(fs)); print(fs[0]['file_path'])
