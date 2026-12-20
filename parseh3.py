import json
for line in open('h3err.txt'):
 try:
  x=json.loads(line); t=x['result']['structuredContent'];
  if 'compile_diagnostics' in t: print(json.dumps(t['compile_diagnostics']['scripts'][-1],indent=2))
 except: pass
