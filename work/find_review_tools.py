import json
raw=open('work/describe_vfxreview.out',encoding='utf-8').read()
# extract all quoted tool names around create/analysis
for key in ['create','analysis','knowledge','approve']:
 print('\n',key)
 pos=0; c=0
 while True:
  pos=raw.lower().find('"name": "'+key,pos)
  if pos<0: break
  print(raw[pos:pos+140]); pos+=10;c+=1
  if c>30: break
