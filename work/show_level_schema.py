import json
j=json.load(open('work/desc_EditorToolset_LevelToolset.out'));t=j['result']['content'][0]['text'];d=json.loads(t)
for info in d['toolsets'].values():
 for x in info['tools']:
  if 'LoadLevel' in x['name'] or 'AddToSceneFromAsset' in x['name'] or 'SaveCurrentLevel' in x['name']:
   print(json.dumps(x,indent=2))
