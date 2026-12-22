import json,glob
for fn in glob.glob('work/desc_*out'):
 try:
  j=json.load(open(fn)); t=j['result']['content'][0]['text']; d=json.loads(t)
  print('\n',fn)
  for x in d.get('tools',[]): print(x['name'],x.get('description','')[:250])
 except Exception as e: pass
