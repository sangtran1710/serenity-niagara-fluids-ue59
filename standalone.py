import requests,json,time,sys
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'standalone','version':'1'}}}); print('init',r.status_code); s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-1B00E85145657F2C35EE8F8C6FB5E559'; base='/Game/VFX/SonatFlow/Research/'; sys_path=base+'NS_CurlOrganic_Standalone_01'
def call(n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}});
 try:
  j=r.json(); t=j.get('result',{}).get('content',[{}])[0].get('text',''); print(n, t[:500]); return j
 except Exception as e: print(n,r.text[:1000]); return {}
call('create_niagara_system',{'asset_path':sys_path,'save_asset':False,'analysis_id':an},2)
for bi,name in enumerate(['CurlLarge','CurlMedium','CurlSmall']):
 ep=base+'NE_CurlOrganic_'+name
 call('create_niagara_emitter',{'asset_path':ep,'add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':an},10+bi)
 out=call('add_niagara_emitter',{'asset_path':sys_path,'source_emitter_path':ep+'.NE_CurlOrganic_'+name,'emitter_name':name,'save_asset':False,'analysis_id':an},20+bi)
 # Custom spawn module
 mn='OrganicSpawn_'+name
 call('create_niagara_scratch_pad_module',{'asset_path':sys_path,'emitter_name':name,'stage':'ParticleSpawn','module_name':mn,'save_asset':False,'analysis_id':an},30+bi)
 phase=bi*2.0943951
 h=f'''float u=frac((float)Particles.UniqueID*0.61803398875); float q=saturate(u); float arc=pow(q,0.82); float width=lerp({18+bi*10}.0,4.0,q); float side=sin(q*3.14159265)*width; float curl=sin(q*6.2831853+{phase})*({12+bi*8}.0)*q; float lift=sin(q*3.14159265)*({34+bi*20}.0); float depth=cos(q*3.14159265+{phase})*({16+bi*8}.0); OutPosition=float3(-120.0+240.0*arc,({-55+bi*55}.0)+side+curl,lift+depth); OutColor=float4({0.95-bi*0.18}, {0.72+bi*0.08}, {0.28+bi*0.12}, 1.0); OutSize=float2({28-bi*5}.0,{28-bi*5}.0)*(1.0-0.35*q);'''
 call('set_niagara_scratch_pad_custom_hlsl',{'asset_path':sys_path,'module_name':mn,'node_name':'OrganicSpawnHLSL_'+name,'hlsl_code':h,'inputs':[{'name':'UniqueID','type':'int','source_parameter':'Particles.UniqueID'}],'outputs':[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutColor','type':'color','target_parameter':'Particles.Color'},{'name':'OutSize','type':'vector2','target_parameter':'Particles.SpriteSize'}],'save_asset':False,'analysis_id':an},40+bi)
call('set_niagara_module_input',{'asset_path':sys_path,'emitter_name':'CurlLarge','stage':'EmitterUpdate','module_name':'SpawnRate','input_name':'Module.SpawnRate','input_type':'float','value':80.0,'save_asset':False,'analysis_id':an},80)
call('compile_niagara_system',{'asset_path':sys_path,'force':True},90)
call('save_niagara_asset',{'asset_path':sys_path},91)
