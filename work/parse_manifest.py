import json,glob
for f in ['Codex_UE59_Harness/CurlContinuum_Research_07/Captures_Research08_world_20261221/CaptureManifest.json']:
 x=json.load(open(f)); print(x.get('summary_metrics'))
