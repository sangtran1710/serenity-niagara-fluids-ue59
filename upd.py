import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'upd','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}); print(n,r.text[:1800]); return r
an='analysis-1B00E85145657F2C35EE8F8C6FB5E559'; p='/Game/VFX/SonatFlow/Research/NS_CurlOrganic_Standalone_01'
c('create_niagara_scratch_pad_module',{'asset_path':p,'emitter_name':'CurlLarge','stage':'ParticleUpdate','module_name':'OrganicUpdate','save_asset':False,'analysis_id':an},2)
c('set_niagara_scratch_pad_custom_hlsl',{'asset_path':p,'module_name':'OrganicUpdate','node_name':'OrganicUpdateHLSL','hlsl_code':'float t=saturate(Particles.Age/max(Particles.Lifetime,0.001)); float x=-90.0+180.0*t; float y=35.0*sin(t*6.2831853); float z=25.0+55.0*sin(t*3.14159265); OutPosition=float3(x,y,z); OutColor=float4(1.0,0.45+0.4*(1.0-t),0.12,1.0);','inputs':[],'outputs':[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutColor','type':'color','target_parameter':'Particles.Color'}],'save_asset':False,'analysis_id':an},3)
c('compile_niagara_system',{'asset_path':p,'force':True},4)
