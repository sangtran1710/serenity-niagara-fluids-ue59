import requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'mat3','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for p in ['/Game/VFX/SonatFlow/Research/M_Research_PorousFoliatedGrain','/Game/VFX/SonatFlow/Materials/M_SonatFlow_LitGrainSprite','/Game/VFX/SonatFlow/Research/M_Research_PorousFoliatedSubBed']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Material','tool_name':'get_material_shader_stats','arguments':{'asset_path':p}}}});print(p,r.text[:2500])
