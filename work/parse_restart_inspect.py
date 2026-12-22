import json
raw=open('work/inspect08_after_restart_continuation.out',encoding='utf-8').read(); o=json.loads(raw); d=json.loads(o['result']['content'][0]['text']);
for e in d['emitters']:
 print(e['name'])
 for st in e['stages']:
  print(st['stage'],[(m['function_name'],m['enabled']) for m in st['modules']])
