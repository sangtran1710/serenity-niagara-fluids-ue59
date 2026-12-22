import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'addfresh','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','emitter_name':'Serenity_CurlVeils_Clean','stage':'ParticleUpdate','module_script_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08.NS_CurlContinuum_Research_08:SP_CurlCleanUpdateFresh','target_index':3,'save_asset':True,'analysis_id':'analysis-7A605CDA4EFB76C9291F5AB526D94F1C'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'add_niagara_module','arguments':a}}});print(r.text)

