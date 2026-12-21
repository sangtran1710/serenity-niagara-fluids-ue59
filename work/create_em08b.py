import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'fresh-emitter08','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(t,a):return s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':t,'arguments':a}}}).json()
a={'asset_path':'/Game/VFX/SonatFlow/Research/NE_CurlVeils_Research_08','add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':'analysis-EBB6D6CF48A6C6BE45778FBD2D145744'};print(json.dumps(c('create_niagara_emitter',a))[:1200])

