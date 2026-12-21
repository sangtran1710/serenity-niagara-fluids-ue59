import json,glob
for f in glob.glob('work/fade_*_fixed.out'):
 try:
  o=json.load(open(f)); d=json.loads(o['result']['content'][0]['text'])
  print('\n',f,d.get('module_filter'))
  for e in d.get('emitters',[]):
   for st in e.get('stages',[]):
    for m in st.get('modules',[]):
     for i in m.get('inputs',[]):
      n=i.get('name','')
      if any(x in n.lower() for x in ['lifetime','age','alpha','color','fade','deltatime']): print(n, i.get('value'), i.get('source'), i.get('script_default_mode'))
 except Exception as ex: print('ERR',f,ex)
