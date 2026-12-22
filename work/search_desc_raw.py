import json
raw=open('work/describe.out',encoding='utf-8').read()
# locate text json by searching tool names manually
for key in ['get_niagara_user','get_user','texture','material','inspect_niagara']:
 print('\nKEY',key)
 idx=0
 while True:
  idx=raw.lower().find(key,idx)
  if idx<0: break
  print(raw[max(0,idx-100):idx+180].replace('\\r',' ').replace('\\n',' ')[:300]); idx+=len(key)
