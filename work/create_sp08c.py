import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'create-sp','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(t,a):return s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':t,'arguments':a}}}).json()
A='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08';aid='analysis-EBB6D6CF48A6C6BE45778FBD2D145744'
for n in ['SP_P23_CurlVeilSpawn','SP_P23_CurlVeilUpdate','SP_P23_CurlVeilApplyColor','ResearchColorContract']:
 a={'asset_path':A,'emitter_name':'Serenity_CurlVeils','module_name':n,'stage':'ParticleUpdate','analysis_id':aid,'save_asset':False}
 print(n,json.dumps(c('create_niagara_scratch_pad_module',a))[:1000])

