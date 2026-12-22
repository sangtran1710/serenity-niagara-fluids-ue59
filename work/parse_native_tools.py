import json
j=json.load(open('work/native_tools.json'))
s=j['result']['tools']
for t in s:
 n=t['name']; d=t.get('description','')
 if any(x in (n+d).lower() for x in ['material','texture','niagara','component','asset']): print(n,'::',d[:120])
