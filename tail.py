import json
j=json.load(open('SP_P23_CurlVeilUpdate_graph.json')); t=json.loads(j['result']['content'][0]['text'])
for n in t['nodes']:
 if 'CustomHlsl' in n.get('class',''):
  h=n.get('custom_hlsl',''); print('len',len(h)); print(h[-6000:])
