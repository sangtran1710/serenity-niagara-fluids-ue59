import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'audit','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'niagara_system_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster.NS_Research_P25_IntegratedSerenityMaster','material_paths':['/Game/VFX/SonatFlow/Materials/MI_SonatFlow_LitGrainSprite'],'compile_shaders':False,'thresholds':{'enabled_renderer_count':{'unit':'renderers','max':4},'observed_particle_count_max':{'unit':'particles','max':1000000}}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'VFXReview','tool_name':'audit_vfx_budget','arguments':a}}}); print(r.text[:12000])

