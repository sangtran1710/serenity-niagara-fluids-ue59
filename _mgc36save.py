import requests,json,time
U='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(U,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'mgcsave','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(U,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster','param_name':'User.MineralGrainContrast','param_type':'float','value':0.36,'save_asset':True,'analysis_id':'analysis-1D51BB5645FD54553E6FB584AAAC6044'}
r=s.post(U,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_user_parameter_default','arguments':a}}}).json();print(json.dumps(r['result']['structuredContent']))

