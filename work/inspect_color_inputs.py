import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'colorinspect','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
for e in ['Serenity_CurlVeils_Clean','Advect_Particles_With_Grid','ParticleSourceEmitter']:
 a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','emitter_name':e,'stage_label':'ParticleUpdate','module_name':'Color','max_inputs_per_module':100}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'get_niagara_module_inputs','arguments':a}}}); print('\n---',e,'---'); print(r.text[:10000])
