import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});o=r.json()['result'].get('structuredContent',r.json());print(tool,json.dumps(o,ensure_ascii=True,indent=2)[:18000]);return o
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06'; sp=p+'.NS_CurlContinuum_Research_06:SP_P23_CurlVeilApplyColor'
c('inspect_niagara_script_graph',{'script_path':sp,'max_nodes':1000,'max_pins_per_node':256})
c('get_niagara_module_inputs',{'asset_path':p,'emitter_name':'Serenity_CurlVeils','stage':'ParticleUpdate'})
