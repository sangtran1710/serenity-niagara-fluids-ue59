import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_module_input','arguments':args}}});print(r.text[:10000])
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06';base={'asset_path':p,'emitter_name':'Serenity_CurlVeils','stage':'ParticleUpdate','module_name':'CurlNoiseForce','input_type':'float','save_asset':True,'analysis_id':'analysis-EBB6D6CF48A6C6BE45778FBD2D145744'}
a=dict(base);a.update({'input_name':'Module.Noise Frequency','value':2.0});c(a)
a=dict(base);a.update({'input_name':'Module.Noise Strength','value':30.0});c(a)
