import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'mi','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}).json(); return r
r=call('get_niagara_module_inputs',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Test','emitter_name':'H2_Carrier','stage_label':'ParticleSpawn'},2)
open('h2_spawn_inputs.json','w').write(json.dumps(r,indent=2)); print(json.dumps(r)[:3000])
r=call('get_niagara_module_inputs',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Test','emitter_name':'H2_Carrier','stage_label':'ParticleUpdate'},3)
open('h2_update_inputs.json','w').write(json.dumps(r,indent=2)); print(json.dumps(r)[:3000])
