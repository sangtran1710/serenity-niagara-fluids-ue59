import json
x=json.load(open('scenecap_schema.json')); d=json.loads(x['result']['content'][0]['text']);
for t in d['toolsets']['SceneCaptureToolset.SceneCaptureToolset']['tools']:
 if t['name'] in ['SceneCaptureToolset.SceneCaptureToolset.Capture','SceneCaptureToolset.SceneCaptureToolset.CaptureEditorViewport','SceneCaptureToolset.SceneCaptureToolset.ListEditorViewports']:
  print(t['name']); print(json.dumps(t['inputSchema'],indent=2)[:12000])
