import requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'multi','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-1B00E85145657F2C35EE8F8C6FB5E559'; p='/Game/VFX/SonatFlow/Research/NS_CurlOrganic_Standalone_01'
def c(n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}); print(n,r.text[:1000]); return r
for i,(em,mn,scale,off,phase) in enumerate([('CurlMedium','OrganicSpawn_CurlMedium',0.72,55.0,2.1),('CurlSmall','OrganicSpawn_CurlSmall',0.46,-55.0,4.2)]):
 h='float u=frac(sin((float)UID*12.9898)*43758.5453); float y=sin(u*6.2831853)*120.0; float z=8.0+160.0*u; OutPosition=float3(0.0,y,z); OutColor=float4(1.0,0.6,0.2,1.0); OutSize=float2(5.0,5.0);'
 c('set_niagara_scratch_pad_custom_hlsl',{'asset_path':p,'module_name':mn,'node_name':'FormationHLSL_'+em,'hlsl_code':h,'inputs':[{'name':'UID','type':'int','source_parameter':'Particles.UniqueID'}],'outputs':[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutColor','type':'color','target_parameter':'Particles.Color'},{'name':'OutSize','type':'vec2','target_parameter':'Particles.SpriteSize'}],'save_asset':True,'analysis_id':an},10+i)
c('compile_niagara_system',{'asset_path':p,'force':True},20)
