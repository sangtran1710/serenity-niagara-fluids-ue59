import requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
for e,h in [('ParticleSourceEmitter','13A09563-40FB-0830-8E4E-0BA4421B5E92'),('Advect_Particles_With_Grid','B48BE107-4989-522E-3798-D78BD1945D72'),('Grid3D_Gas_Master_Emitter','4DC463C9-4011-9F47-DDA8-FA88F64E2C40')]:
 a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','emitter_name':e,'expected_emitter_handle_id':h,'save_asset':True,'analysis_id':'analysis-7A605CDA4EFB76C9291F5AB526D94F1C'}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'remove_niagara_emitter','arguments':a}}}); print(e,r.text[:1200])
