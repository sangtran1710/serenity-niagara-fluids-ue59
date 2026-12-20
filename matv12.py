import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'matinspect','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for i,(n,a) in enumerate([('inspect_material',{'asset_path':'/Engine/BasicShapes/BasicShapeMaterial'}),('inspect_material_instance',{'asset_path':'/Engine/BasicShapes/BasicShapeMaterial'})],2):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Material','tool_name':n,'arguments':a}}}); print(n,r.text[:12000]);

