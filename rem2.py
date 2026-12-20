import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'rem2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-ADB6D834461C498E8B4E74914D5D2136'; asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster';
for i,(n,g) in enumerate([('H2_Carrier_Ribbon1','6EB66349-4519-1305-BA34-12A193737BA5'),('H2_Carrier_Ribbon2','3B32A3D5-4B6B-73D7-707C-CEAADBB23B08')]):
 a={'asset_path':asset,'emitter_name':n,'expected_emitter_handle_id':g,'save_asset':False,'analysis_id':an};r=s.post(u,json={'jsonrpc':'2.0','id':i+2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'remove_niagara_emitter','arguments':a}}});print(r.text[:2000])
