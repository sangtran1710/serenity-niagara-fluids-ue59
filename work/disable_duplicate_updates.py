import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'disabledup','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
A='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08'; aid='analysis-7A605CDA4EFB76C9291F5AB526D94F1C'; path=A+'.NS_CurlContinuum_Research_08:SP_CurlCleanUpdateFresh'
# disable from highest to lowest, indices stable
for i in [7,6,5,4]:
 a={'asset_path':A,'emitter_name':'Serenity_CurlVeils_Clean','stage':'ParticleUpdate','module_index':i,'expected_module_script_path':path,'enabled':False,'save_asset':True,'analysis_id':aid}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_module_enabled','arguments':a}}}); print(i,r.text[:500])
