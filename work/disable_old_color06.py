import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});o=r.json()['result'].get('structuredContent',r.json());print(json.dumps(o,ensure_ascii=True,indent=2)[:12000]);return o
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06';a='analysis-EBB6D6CF48A6C6BE45778FBD2D145744';e='Serenity_CurlVeils'
c('set_niagara_module_enabled',{'asset_path':p,'emitter_name':e,'stage':'ParticleUpdate','module_index':5,'expected_module_script_path':p+'.NS_CurlContinuum_Research_06:SP_P23_CurlVeilApplyColor','enabled':False,'save_asset':True,'analysis_id':a})
c('compile_niagara_system',{'asset_path':p,'force':True})
c('inspect_niagara_system',{'asset_path':p})
