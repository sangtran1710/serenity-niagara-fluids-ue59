import json
j=json.load(open('work/probe08_baseline_after_restart3.out'))['result']['structuredContent']
print(j.keys())
for k,v in j.items():
 if 'fade' in k.lower() or 'life' in k.lower() or 'color' in k.lower() or 'seam' in k.lower(): print(k,v)
