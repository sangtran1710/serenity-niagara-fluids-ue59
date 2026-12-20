import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'issues','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'
for i,(n,a) in enumerate([('get_niagara_stack_issues',{'asset_path':asset}),('get_niagara_module_inputs',{'asset_path':asset,'emitter_name':'Serenity_CurlVeils','stage_label':'ParticleUpdate','module_name':'SP_H2_TipCarrierAdvection','max_modules':500,'max_inputs_per_module':100})],2):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}); print(n,r.text[:12000]);open(n+'.out.json','w').write(r.text)
