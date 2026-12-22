import json,re
for fn in ['work/desc_EditorToolset_EditorAppToolset.out','work/desc_EditorToolset.out','work/desc_NiagaraToolsets.out']:
 try:
  j=json.load(open(fn)); txt=j['result']['content'][0]['text']; d=json.loads(txt)
  print('\nFILE',fn)
  for ts,info in d.get('toolsets',{}).items():
   for t in info.get('tools',[]):
    n=t['name']
    if any(k in n.lower() for k in ['python','spawn','niagara','component','activate','pie','compile']): print(ts,n)
 except Exception as e: print(e)
