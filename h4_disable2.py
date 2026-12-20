import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h4disable2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-AC3DEBE243DC91F36763C3B6DF8BA206'; asset='/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField'
def c(i,em,stage,idx,path):
 a={'asset_path':asset,'emitter_name':em,'stage':stage,'module_index':idx,'expected_module_script_path':path,'enabled':False,'save_asset':False,'analysis_id':an}
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_module_enabled','arguments':a}}}).json(); print(em,stage,idx,json.dumps(r)[:2500])
c(2,'CurlFieldCPU','EmitterUpdate',1,'/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity')
c(3,'CurlFieldCPU','ParticleUpdate',2,'/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity')
c(4,'GroundFieldCPU','EmitterUpdate',1,'/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity')
c(5,'GroundFieldCPU','ParticleUpdate',2,'/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity')
