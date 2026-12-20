import json
x=json.load(open('h3_inspect.json')); t=json.loads(x['result']['content'][0]['text'])
for e in t['emitters']:
 for st in e['stages']:
  print(st['stage'], [m['function_name'] for m in st.get('modules',[])])
