import json
for fn in ['work/forge_describe.out','work/describe.out']:
 try:
  j=json.load(open(fn)); t=j['result']['content'][0]['text'];
  print('FILE',fn)
  for line in t.splitlines():
   if 'material' in line.lower() or 'texture' in line.lower(): print(line[:300])
 except Exception as e: print(e)
