import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06.NS_CurlContinuum_Research_06:SP_P23_CurlVeilApplyColor'
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'inspect_niagara_script_graph','arguments':{'script_path':p,'max_nodes':1000,'max_pins_per_node':512}}}})
o=r.json()['result']['structuredContent'];
for n in o.get('nodes',[]):
 print(json.dumps({k:v for k,v in n.items() if k not in ('pins',)},ensure_ascii=True))
 if n.get('class','').lower().find('custom')>=0: print('CUSTOM',json.dumps(n,ensure_ascii=True)[:12000])
