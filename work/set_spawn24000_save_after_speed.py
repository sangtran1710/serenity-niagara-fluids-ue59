import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'spawn24000','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','emitter_name':'Serenity_CurlVeils_Clean','stage':'EmitterUpdate','module_name':'SpawnRate','input_name':'Module.SpawnRate','input_type':'float','value':24000.0,'save_asset':True,'analysis_id':'analysis-36313C0A44F56DD57CD81AA204D00EEA'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_module_input','arguments':a}}});print(r.text)

