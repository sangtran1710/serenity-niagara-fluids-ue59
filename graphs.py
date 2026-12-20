import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'graph2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
base='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster.NS_Research_P25_IntegratedSerenityMaster:'
for k,name in enumerate(['SP_P23_CurlVeilUpdate','SP_P23_CurlVeilSpawn'],2):
 path=base+name;r=s.post(u,json={'jsonrpc':'2.0','id':k,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'inspect_niagara_script_graph','arguments':{'script_path':path,'max_nodes':1000,'max_pins_per_node':100}}}}); open(name+'_graph.json','w').write(r.text); print(name,len(r.text))
