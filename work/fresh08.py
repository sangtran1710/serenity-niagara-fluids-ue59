import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'fresh08','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(ts,t,a):return s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':t,'arguments':a}}}).json()
A='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08'; src='/Game/VFX/SonatFlow/Research/NS_Grid3D_StockReference'; aid='analysis-EBB6D6CF48A6C6BE45778FBD2D145744'
print(json.dumps(c('Python','execute_python',{'analysis_id':aid,'script':f"import unreal\nassert unreal.EditorAssetLibrary.duplicate_asset('{src}','{A}')\nprint('DUPLICATED')"}))[:1000])
print(json.dumps(c('Niagara','inspect_niagara_system',{'asset_path':A,'max_modules':20}))[:500])
