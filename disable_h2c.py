import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'disable','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'
args={'asset_path':asset,'emitter_name':'Serenity_CurlVeils','stage':'ParticleUpdate','module_index':4,'expected_module_script_path':asset+'.NS_Research_P25_IntegratedSerenityMaster:SP_H2_TipCarrierAdvection','enabled':False,'save_asset':True,'analysis_id':'analysis-8D8A53134334D36BCA36238B6F48BCA7'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_module_enabled','arguments':args}}}); print(r.text)

