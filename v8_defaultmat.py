import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'groundiso','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
an='analysis-E3BCF60846A1D0C1E58D45940D3F94DD';asset='/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV8';
def c(i,t,a):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':t,'arguments':a}}});print(i,t,r.text[:500])
for i,e in [(2,'GroundCarrierCPU'),(3,'HeroCurlCPU')]: c(i,'set_niagara_renderer_property',{'asset_path':asset,'emitter_name':e,'renderer_index':0,'property_name':'Material','value':'/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial','save_asset':False,'analysis_id':an})
c(4,'set_niagara_module_input',{'asset_path':asset,'emitter_name':'HeroCurlCPU','stage':'EmitterUpdate','module_name':'SpawnRate','input_name':'Module.SpawnRate','input_type':'float','value':0.0,'save_asset':False,'analysis_id':an})

