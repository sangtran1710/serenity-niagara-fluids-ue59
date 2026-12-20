import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'inp','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV6','emitter_name':'GroundCarrierCPU','stage_label':'ParticleSpawn','module_name':'SetVariables_5CF20A054CAF5C16D97A1E8E49BBE7EA','max_modules':50,'max_inputs_per_module':100}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'get_niagara_module_inputs','arguments':a}}});print(r.text[:10000])


