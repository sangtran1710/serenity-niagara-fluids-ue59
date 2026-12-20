import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'ribtest','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}); print(n,r.text[:3000]);
an='analysis-ADB6D834461C498E8B4E74914D5D2136'; asset='/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Test'
c('add_niagara_renderer',{'asset_path':asset,'emitter_name':'H2_Carrier','renderer_type':'ribbon','save_asset':False,'analysis_id':an},2)
c('get_niagara_renderer_properties',{'asset_path':asset,'emitter_name':'H2_Carrier'},3)
