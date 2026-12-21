import json
x=json.load(open('work/forge_describe.out'))
sc=x['result']['structuredContent']
for t in sc['tools']:
 n=t['name']
 if any(k in n.lower() for k in ['clone','copy','create','system','analysis','visual','emitter','module','simulation','compile','stack','inspect']): print(n, '|', t.get('description','')[:150])
