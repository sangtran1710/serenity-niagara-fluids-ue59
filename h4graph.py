import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h4graph','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
base='/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField.NS_H4_CPU_CurlField:'
for i,n in enumerate(['H4_CurlVisual','H4_GroundVisual'],2):
 path=base+n;r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'inspect_niagara_script_graph','arguments':{'script_path':path,'max_nodes':200,'max_pins_per_node':100}}}});open(n+'.json','w').write(r.text); t=r.json()['result']['structuredContent'];
 for nd in t['nodes']:
  if 'CustomHlsl' in nd.get('class',''): print(n,nd.get('custom_hlsl','')[:5000]); print('pins',[(p['name'],p['direction'],p['niagara_type']) for p in nd['pins']])
