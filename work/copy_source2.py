import json,urllib.request
u='http://127.0.0.1:19090/mcp'; h={'Content-Type':'application/json','Accept':'application/json'}; r=urllib.request.urlopen(urllib.request.Request(u,data=json.dumps({'jsonrpc':'2.0','id':0,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'stock-advection-test','version':'1'}}}).encode(),headers=h,method='POST')); h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); urllib.request.urlopen(urllib.request.Request(u,data=b'{"jsonrpc":"2.0","method":"notifications/initialized"}',headers=h,method='POST'))
def c(t,a):
 b={'jsonrpc':'2.0','id':1,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':t,'arguments':a}}}; return json.loads(urllib.request.urlopen(urllib.request.Request(u,data=json.dumps(b).encode(),headers=h,method='POST')).read())
base={'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_07','emitter_name':'ParticleSourceEmitter','stage':'ParticleUpdate','module_script_path':'/NiagaraFluids/Modules/Grid3D/Advect_Particles_With_Grid.Advect_Particles_With_Grid','analysis_id':'analysis-EBB6D6CF48A6C6BE45778FBD2D145744','save_asset':False}; print(json.dumps(c('add_niagara_module',base))[:3000]); print(json.dumps(c('compile_niagara_system',{'asset_path':base['asset_path'],'force':True}))[:1500])


