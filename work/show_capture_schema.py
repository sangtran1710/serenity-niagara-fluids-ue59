import json
from pathlib import Path
raw=Path('work/desc_SceneCaptureToolset.out').read_text(); j=json.loads(raw); txt=j['result']['content'][0]['text']; d=json.loads(txt)
for t in d['toolsets']['SceneCaptureToolset.SceneCaptureToolset']['tools']:
 if 'CaptureGameViewport' in t['name'] or t['name'].endswith('RecordViewport'):
  print(json.dumps(t,indent=2))
