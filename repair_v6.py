import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();headers={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=headers,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'v6repair','version':'1'}}});headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=headers,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,tn,a):
 r=s.post(u,headers=headers,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tn,'arguments':a}}});print(tn,r.text[:1800])
an='analysis-E3BCF60846A1D0C1E58D45940D3F94DD';asset='/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV6'
# disable inherited force/color modules in each emitter
for i,e in enumerate(['GroundCarrierCPU','HeroCurlCPU'],2):
 for j,path in [(1,'/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity')]:
  c(i,'set_niagara_module_enabled',{'asset_path':asset,'emitter_name':e,'stage':'ParticleSpawn','module_index':j,'expected_module_script_path':path,'enabled':False,'save_asset':False,'analysis_id':an})
 for j,path in [(1,'/Niagara/Modules/Update/Color/Color.Color'),(2,'/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity')]:
  c(i+10+j,'set_niagara_module_enabled',{'asset_path':asset,'emitter_name':e,'stage':'ParticleUpdate','module_index':j,'expected_module_script_path':path,'enabled':False,'save_asset':False,'analysis_id':an})
# update custom hlsl with color output
hground='''float idf=(float)UID; float u=frac(idf*0.61803398875); float v=frac(idf*0.38196601125); float w=frac(idf*0.754877666); float x=(u-0.5)*330.0; float y=-125.0+v*105.0; float ripple=sin(u*18.0+v*7.0)*4.0+sin(v*31.0)*2.0; float z=10.0+ripple+(w-0.5)*10.0; OutPosition=float3(x,y,z); float s=1.15+0.85*(0.5+0.5*sin(idf*1.73)); OutSpriteSize=float2(s,s); OutColor=float4(0.52,0.54,0.56,1.0);'''
hhero='''float idf=(float)UID; float q=frac(idf*0.61803398875); float r=frac(idf*0.38196601125); float t=pow(q,0.64); float ang=3.14159265*(0.10+1.36*t); float cx=92.0-180.0*t; float cy=-38.0+132.0*sin(ang); float cz=30.0+165.0*t; float rad=9.0+28.0*(1.0-t)+6.0*sin(3.14159265*t); float a=6.2831853*r; float ox=cos(a)*rad*(0.72+0.28*(1.0-t)); float oy=sin(a)*rad; float oz=(frac(idf*0.754877666)-0.5)*rad*0.9; OutPosition=float3(cx+ox,cy+oy,cz+oz); float s=1.0+1.8*(1.0-t); OutSpriteSize=float2(s,s); OutColor=float4(0.58,0.60,0.63,1.0);'''
for i,n,code in [(30,'GroundCarrierFilled',hground),(31,'HeroCurlFilled',hhero)]:
 c(i,'set_niagara_scratch_pad_custom_hlsl',{'asset_path':asset,'module_name':n,'node_name':n+'HLSL2','hlsl_code':code,'inputs':[{'name':'UID','type':'int','source_parameter':'Particles.UniqueID'}],'outputs':[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutSpriteSize','type':'vec2','target_parameter':'Particles.SpriteSize'},{'name':'OutColor','type':'color','target_parameter':'Particles.Color'}],'save_asset':False,'analysis_id':an})

