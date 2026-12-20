import json
j=json.load(open('h2_graph_inspect.json')); t=json.loads(j['result']['content'][0]['text'])
for n in t['nodes']:
 if 'CustomHlsl' in n.get('class','') or 'Custom' in n.get('title',''):
  print(json.dumps(n,indent=2))
