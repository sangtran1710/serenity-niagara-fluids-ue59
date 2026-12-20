import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'ribbon2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'; aid='analysis-ADB6D834461C498E8B4E74914D5D2136'
def c(tool,args,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}}); print(tool,r.text[:4000]); return r
c('remove_niagara_renderer',{'asset_path':asset,'emitter_name':'Serenity_TipCarriers_Test','renderer_index':0,'expected_renderer_class':'NiagaraSpriteRendererProperties','save_asset':False,'analysis_id':aid},2)
c('add_niagara_renderer',{'asset_path':asset,'emitter_name':'Serenity_TipCarriers_Test','renderer_type':'ribbon','material_path':'/Game/VFX/SonatFlow/Materials/MI_SonatFlow_LitGrainSprite','save_asset':False,'analysis_id':aid},3)
