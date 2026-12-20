import json
for fn in ['SP_P23_CurlVeilUpdate_graph.json','SP_P23_CurlVeilSpawn_graph.json']:
 j=json.load(open(fn)); t=json.loads(j['result']['content'][0]['text']);print('\n',fn,t.get('last_compile_status'),t.get('vm_executable_valid'))
 for n in t['nodes']:
  if 'CustomHlsl' in n.get('class',''):
   print(n['title'],n.get('custom_hlsl','')[:800],n.get('script_usage'))
