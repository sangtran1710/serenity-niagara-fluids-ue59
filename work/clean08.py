import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'clean08','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(t,a):return s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':t,'arguments':a}}}).json()
A='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08';aid='analysis-EBB6D6CF48A6C6BE45778FBD2D145744'
print(json.dumps(c('remove_niagara_emitter',{'asset_path':A,'emitter_name':'Serenity_CurlVeils','expected_emitter_handle_id':'','analysis_id':aid,'save_asset':False}))[:800])
code=f"import unreal\nprint(unreal.EditorAssetLibrary.save_asset('{A}',False))"
print(json.dumps(c('execute_python',{'analysis_id':aid,'script':code}))[:1000])
