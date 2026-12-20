import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'clone','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'; args={'asset_path':asset,'source_emitter_name':'Serenity_CurlVeils','expected_source_emitter_handle_id':'6FFE295F4B28DA9587F3CFA8A3AEA4D8','emitter_name':'Serenity_TipCarriers_Test','save_asset':False,'analysis_id':'analysis-ADB6D834461C498E8B4E74914D5D2136'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'clone_niagara_emitter_instance','arguments':args}}}); print(r.text)

