import json
for fn in ['work/desc_EditorToolset_EditorAppToolset.out','work/desc_EditorToolset_LevelToolset.out','work/desc_Engine.out']:
 try:
  j=json.load(open(fn)); t=j['result']['content'][0]['text']; d=json.loads(t)
  print('\n',fn)
  for ts,info in d.get('toolsets',{}).items():
   for tool in info.get('tools',[]): print(tool['name'],tool['description'][:120].replace('\n',' '))
 except Exception as e: print(e)
