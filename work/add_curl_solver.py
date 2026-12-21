import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});o=r.json()['result'].get('structuredContent',r.json());print(tool,json.dumps(o,ensure_ascii=True,indent=2)[:14000]);return o
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06';a='analysis-EBB6D6CF48A6C6BE45778FBD2D145744';e='Serenity_CurlVeils'
c('add_niagara_module',{'asset_path':p,'emitter_name':e,'stage':'ParticleUpdate','module_script_path':'/Niagara/Modules/Update/Forces/V2/CurlNoiseForce.CurlNoiseForce','target_index':2,'suggested_name':'CurlNoiseForce_ResearchPrototype','save_asset':True,'analysis_id':a})
c('add_niagara_module',{'asset_path':p,'emitter_name':e,'stage':'ParticleUpdate','module_script_path':'/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity','target_index':3,'suggested_name':'SolveForcesAndVelocity_ResearchPrototype','save_asset':True,'analysis_id':a})
c('inspect_niagara_system',{'asset_path':p})
c('get_niagara_stack_issues',{'asset_path':p})
