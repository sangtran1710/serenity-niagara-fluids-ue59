import json
x=json.load(open('work/inspect08full.out')) if False else None
s=open('work/inspect08full.out').read();
for i,l in enumerate(s.splitlines()):
 if 'SP_CurlCleanUpdate' in l: print(i,l.strip())
