import json,base64
x=json.load(open('scratch_scene_capture.json')); c=x['result']['content']; img=next(z for z in c if z.get('type')=='image'); open('Deliverables/ScratchCapture_3x4_20261220.png','wb').write(base64.b64decode(img['data'])); print('saved')
