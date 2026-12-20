import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'old','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for path in ['/Game/VFX/SonatFlow/Systems/NS_SonatFlow_SerenityFinalMaster','/Game/VFX/SonatFlow/Systems/NS_SonatFlow_PorousFoliatedSilk_GPU_576k']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'inspect_niagara_system','arguments':{'asset_path':path,'max_emitters':32,'max_modules':500}}}}); print(path,r.text[:3000])
