import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'order','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV6','emitter_name':'SpriteFieldCPU','stage_label':'ParticleSpawn','max_modules':30,'max_inputs_per_module':10};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'inspect_niagara_system','arguments':{'asset_path':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV6','max_emitters':4,'max_modules':100}}}});open('v6inspect.json','w').write(r.text); print(r.text[:2500])


