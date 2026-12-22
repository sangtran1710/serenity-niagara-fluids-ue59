import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'fade','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
for mn in ['InitializeParticle','InitializeParticle2D','SpawnBurstInstantaneous']:
 a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','emitter_name':'Serenity_CurlVeils_Clean','stage_label':'ParticleSpawn','module_name':mn}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'get_niagara_module_inputs','arguments':a}}});open('work/fade_spawn_'+mn+'.out','w').write(r.text);print(mn,r.status_code,len(r.text))
