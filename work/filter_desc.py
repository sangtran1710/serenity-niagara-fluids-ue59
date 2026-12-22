import json
j=json.load(open('work/describe_vfxreview.out'))
t=j['result']['content'][0]['text']
for l in t.splitlines():
 if any(x in l.lower() for x in ['material','texture','component','color']): print(l)
