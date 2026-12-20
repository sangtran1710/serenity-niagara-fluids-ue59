import json
j=json.load(open('VFXReview_describe.json')); t=j['result']['structuredContent']
for x in t['tools']:
 if x['name']=='capture_niagara_editor_preview_sequence': print(json.dumps(x,indent=2))
