import json,base64
x=json.load(open('scratch_scene_capture.json')); img=next(z for z in x['result']['content'] if z.get('type')=='image');open('Deliverables/ScratchV2Capture_3x4_20261221.png','wb').write(base64.b64decode(img['data']))
