import json
j=json.load(open('work/vfx_tools.json'))
txt=j['result']['content'][0]['text']; j2=json.loads(txt)
for ts,info in j2.get('toolsets',{}).items():
 for t in info.get('tools',[]):
  n=t['name']; d=t.get('description','')
  if any(x in (n+d).lower() for x in ['material','texture','niagara','component','asset']): print(ts,n,'::',d[:140])
