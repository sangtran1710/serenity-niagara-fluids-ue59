import json
for fn in ['SP_P23_CurlVeilUpdate_graph.json','SP_P23_CurlVeilSpawn_graph.json']:
 j=json.load(open(fn)); t=json.loads(j['result']['content'][0]['text']);
 for n in t['nodes']:
  if 'CustomHlsl' in n.get('class',''):
   print('\n',fn,'pins')
   for p in n['pins']: print(p['index'],p['name'],p['direction'],p['niagara_type'],len(p.get('links',[])))
