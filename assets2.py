import requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'ar2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for tool,a in [('list_assets_under_path',{'path':'/Game/VFX/SonatFlow'}),('find_assets_by_class',{'class_name':'StaticMesh','path_prefix':'/Game'})]:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'AssetRegistry','tool_name':tool,'arguments':a}}}); print(tool,r.text[:12000])
