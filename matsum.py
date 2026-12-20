import json
x=json.load(open('mat_exact.json')); t=x['result']['structuredContent']
for e in t.get('expressions',[]):
 if e.get('parameter_name') or 'Texture' in e.get('class',''): print(e.get('class'), e.get('parameter_name'), e.get('description'))
