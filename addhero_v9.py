import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'v2_add','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-E3BCF60846A1D0C1E58D45940D3F94DD';asset='/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV9';src='/Game/VFX/SonatFlow/Research/NE_DenseGroundCarrier_HeroCurlScratchV5_Hero.NE_DenseGroundCarrier_HeroCurlScratchV5_Hero'
a={'asset_path':asset,'source_emitter_path':src,'emitter_name':'HeroCurlCPU','save_asset':False,'analysis_id':an}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'add_niagara_emitter','arguments':a}}});print(r.text)


