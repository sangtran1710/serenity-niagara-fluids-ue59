import json
p='work/desc_SceneCaptureToolset.out'; raw=json.load(open(p)); t=json.loads(raw['result']['content'][0]['text']);
for x in t['toolsets']['SceneCaptureToolset.SceneCaptureToolset']['tools']:
 print(x['name'],json.dumps(x['inputSchema']))
