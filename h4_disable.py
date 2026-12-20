import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h4disable','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-875783DE4D455342A11A7781396659D4'; asset='/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField'
for i,em in enumerate(['CurlFieldCPU','GroundFieldCPU'],2):
 a={'asset_path':asset,'emitter_name':em,'stage':'ParticleSpawn','module_index':1,'expected_module_script_path':'/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity','enabled':False,'save_asset':False,'analysis_id':an}
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_module_enabled','arguments':a}}}).json(); print(em,json.dumps(r)[:2500])
