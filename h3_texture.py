import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'tex','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(i,tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}}).json(); print(tool,json.dumps(r)[:2500]); return r
an='analysis-1085EE7E401250166FC14DBAD1803693'; asset='/Game/VFX/SonatFlow/Research/NS_H3_CPU_Field';
c(2,'add_niagara_texture_user_parameter',{'asset_path':asset,'parameter_name':'ColorTexture','default_texture_path':'/Engine/EngineResources/DefaultTexture.DefaultTexture','save_asset':False,'analysis_id':an});
c(3,'add_niagara_module',{'asset_path':asset,'emitter_name':'SpriteFieldCPU','stage':'ParticleUpdate','module_script_path':'/Niagara/Modules/Update/Textures/SampleTexture.SampleTexture','save_asset':False,'analysis_id':an});
