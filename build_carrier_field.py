import requests,json,sys,time
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'carrier_field','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-ADB6D834461C498E8B4E74914D5D2136'; base='/Game/VFX/SonatFlow/Research/'; sys=base+'NS_H2_Carrier_Field_01'
def call(n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}).json()
 out=r.get('result',{}).get('structuredContent',{})
 if not out.get('success',True): print(n,'FAIL',out); sys.exit(1)
 print(n,'OK',out.get('emitter_name',out.get('module_name',out.get('renderer_index','')))); return out
call('create_niagara_system',{'asset_path':sys,'save_asset':False,'analysis_id':an},2)
for bi,scale in enumerate([1.55,1.0,0.55]):
 ep=base+f'NE_H2_Carrier_Field_{bi}'
 call('create_niagara_emitter',{'asset_path':ep,'add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':an},10+bi)
 en=call('add_niagara_emitter',{'asset_path':sys,'source_emitter_path':ep+f'.NE_H2_Carrier_Field_{bi}','emitter_name':f'Carrier{bi}','save_asset':False,'analysis_id':an},20+bi)['emitter_name']
 # add ribbon first, remove default sprite second based on inspected index 1/0
 call('add_niagara_renderer',{'asset_path':sys,'emitter_name':en,'renderer_type':'ribbon','material_path':'/Game/VFX/SonatFlow/Materials/MI_SonatFlow_LitGrainSprite.MI_SonatFlow_LitGrainSprite','save_asset':False,'analysis_id':an},30+bi)
 call('remove_niagara_renderer',{'asset_path':sys,'emitter_name':en,'renderer_index':0,'expected_renderer_class':'NiagaraSpriteRendererProperties','save_asset':False,'analysis_id':an},35+bi)
 # scratch module
 mod=f'CarrierFieldSpawn_{bi}'
 call('create_niagara_scratch_pad_module',{'asset_path':sys,'emitter_name':en,'stage':'ParticleSpawn','module_name':mod,'save_asset':False,'analysis_id':an},40+bi)
 phase=[0.0,2.0943951,4.1887902][bi]
 h=f'''int k = UID % 48; float t = saturate((float)k / 47.0); float s = sin(3.14159265*t); float c = cos(3.14159265*t); float reach = lerp(3.0, {92.0*scale:.3f}, pow(t,0.82)); float baseY = ({bi}-1.0)*58.0; float y = baseY + ({22.0*scale:.3f})*(t-0.5) + ({12.0*scale:.3f})*sin({phase:.7f}+4.2*t)*s; float z = 8.0 + ({52.0*scale:.3f})*s + ({10.0*scale:.3f})*sin({phase:.7f}+2.0*t)*s; OutPosition=float3(-reach,y,z); OutColor=float4(0.25+0.20*{bi},0.65+0.10*t,1.0-0.12*{bi},1.0); OutRibbonLinkOrder=(float)UID;'''
 call('set_niagara_scratch_pad_custom_hlsl',{'asset_path':sys,'module_name':mod,'node_name':f'CarrierFieldHLSL_{bi}','hlsl_code':h,'inputs':[{'name':'UID','type':'int','source_parameter':'Particles.UniqueID'}],'outputs':[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutColor','type':'color','target_parameter':'Particles.Color'},{'name':'OutRibbonLinkOrder','type':'float','target_parameter':'Particles.RibbonLinkOrder'}],'save_asset':False,'analysis_id':an},50+bi)
 call('set_niagara_ribbon_link_order_binding',{'asset_path':sys,'emitter_name':en,'renderer_index':0,'attribute_name':'Particles.RibbonLinkOrder','save_asset':False,'analysis_id':an},60+bi)
 call('set_niagara_module_input',{'asset_path':sys,'emitter_name':en,'stage':'EmitterUpdate','module_name':'SpawnRate','input_name':'Module.SpawnRate','input_type':'float','value':30.0,'save_asset':False,'analysis_id':an},70+bi)
 # lifetime default module name from default emitter should be SetVariables... get later, leave 5s
call('compile_niagara_system',{'asset_path':sys,'force':True},99)
print('SYSTEM',sys)
