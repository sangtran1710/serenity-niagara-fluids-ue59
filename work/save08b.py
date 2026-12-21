import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'save08','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(ts,t,a):return s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':t,'arguments':a}}}).json()
A='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08';print(json.dumps(c('VFXReview','get_niagara_compile_diagnostics',{'asset_path':A}))[:1500]);print(json.dumps(c('Python','execute_python',{'analysis_id':'analysis-EBB6D6CF48A6C6BE45778FBD2D145744','script':f"import unreal\na=unreal.load_asset('{A}')\nprint(unreal.EditorAssetLibrary.save_loaded_asset(a,False))"}))[:800])

