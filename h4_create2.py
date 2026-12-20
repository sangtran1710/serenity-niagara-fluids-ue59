import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h4base','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-875783DE4D455342A11A7781396659D4'; sys='/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField'; ep='/Game/VFX/SonatFlow/Research/NE_H4_CPU_CurlField'
def c(i,n,a):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}).json();print(n,json.dumps(r)[:1800]);return r
c(2,'create_niagara_system',{'asset_path':sys,'save_asset':False,'analysis_id':an})
c(3,'create_niagara_emitter',{'asset_path':ep,'add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':an})
c(4,'add_niagara_emitter',{'asset_path':sys,'source_emitter_path':ep+'.NE_H4_CPU_CurlField','emitter_name':'CurlFieldCPU','save_asset':False,'analysis_id':an})
c(5,'set_niagara_renderer_property',{'asset_path':sys,'emitter_name':'CurlFieldCPU','renderer_index':0,'property_name':'Material','value':'/Game/VFX/SonatFlow/Materials/MI_SonatFlow_LitGrainSprite.MI_SonatFlow_LitGrainSprite','save_asset':False,'analysis_id':an})
