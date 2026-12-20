import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'3r','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-ADB6D834461C498E8B4E74914D5D2136'; base='/Game/VFX/SonatFlow/Research/';
def c(n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}); print(n, r.text[:1000]); return r
c('create_niagara_system',{'asset_path':base+'NS_H2_ThreeRibbon_Test','save_asset':False,'analysis_id':an},2)
for bi in range(3):
 ep=base+f'NE_H2_Ribbon_{bi}'
 c('create_niagara_emitter',{'asset_path':ep,'add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':an},10+bi)
 c('add_niagara_emitter',{'asset_path':base+'NS_H2_ThreeRibbon_Test','source_emitter_path':ep+'.NE_H2_Ribbon_'+str(bi),'emitter_name':'Ribbon_'+str(bi),'save_asset':False,'analysis_id':an},20+bi)
 c('add_niagara_renderer',{'asset_path':base+'NS_H2_ThreeRibbon_Test','emitter_name':'Ribbon_'+str(bi),'renderer_type':'ribbon','material_path':'/Game/VFX/SonatFlow/Materials/MI_SonatFlow_LitGrainSprite.MI_SonatFlow_LitGrainSprite','save_asset':False,'analysis_id':an},30+bi)
 c('set_niagara_ribbon_link_order_binding',{'asset_path':base+'NS_H2_ThreeRibbon_Test','emitter_name':'Ribbon_'+str(bi),'renderer_index':1,'attribute_name':'Particles.Age','save_asset':False,'analysis_id':an},40+bi)
 c('create_niagara_scratch_pad_module',{'asset_path':base+'NS_H2_ThreeRibbon_Test','emitter_name':'Ribbon_'+str(bi),'stage':'ParticleSpawn','module_name':f'RibbonSpawn_{bi}','save_asset':False,'analysis_id':an},50+bi)
 phase=bi*2.0943951
 h=f'''float f=(float)UID; float t=frac(f*0.61803398875); float s=sin(3.14159265*t); float reach=lerp(2.0,92.0,pow(t,0.86)); float y=({bi}-1.0)*56.0+(t-0.5)*34.0+11.0*sin({phase}+4.0*t)*s; float z=10.0+62.0*s+8.0*sin({phase}+2.0*t)*s; OutPosition=float3(-reach,y,z); OutSpriteSize=float2(3.0,3.0); OutColor=float4(0.25+0.25*{bi},0.65+0.12*t,1.0-0.18*{bi},1.0);'''
 c('set_niagara_scratch_pad_custom_hlsl',{'asset_path':base+'NS_H2_ThreeRibbon_Test','module_name':f'RibbonSpawn_{bi}','node_name':f'RibbonHLSL_{bi}','hlsl_code':h,'inputs':[{'name':'UID','type':'int','source_parameter':'Particles.UniqueID'}],'outputs':[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutSpriteSize','type':'vec2','target_parameter':'Particles.SpriteSize'},{'name':'OutColor','type':'color','target_parameter':'Particles.Color'}],'save_asset':False,'analysis_id':an},60+bi)
 c('set_niagara_module_input',{'asset_path':base+'NS_H2_ThreeRibbon_Test','emitter_name':'Ribbon_'+str(bi),'stage':'EmitterUpdate','module_name':'SpawnRate','input_name':'Module.SpawnRate','input_type':'float','value':80.0,'save_asset':False,'analysis_id':an},70+bi)
c('compile_niagara_system',{'asset_path':base+'NS_H2_ThreeRibbon_Test','force':True},99)
