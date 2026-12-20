import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'probe','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'});
for i,(toolset,tool,args) in enumerate([('AssetRegistry','inspect_static_mesh_sampling',{'asset_path':'/Engine/BasicShapes/Sphere.Sphere','lod_index':0}),('Material','inspect_material',{'material_path':'/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial'})],2):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':toolset,'tool_name':tool,'arguments':args}}}); print(tool, r.text[:10000])

