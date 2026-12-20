import requests,json,sys
sys.stdout.reconfigure(encoding='utf8')
u='http://127.0.0.1:19091/mcp';s=requests.Session();headers={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=headers,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'v4hlsl','version':'1'}}});headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=headers,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,ts,tn,a):
 r=s.post(u,headers=headers,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':tn,'arguments':a}}}); print(tn,r.text[:2500]); return r.json()
an='analysis-E3BCF60846A1D0C1E58D45940D3F94DD'; asset='/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV4'
# add modules
for i,e,n in [(2,'GroundCarrierCPU','GroundCarrierVolume'),(3,'HeroCurlCPU','HeroCurlVolume')]:
 c(i,'Niagara','create_niagara_scratch_pad_module',{'asset_path':asset,'emitter_name':e,'stage':'ParticleUpdate','module_name':n,'save_asset':False,'analysis_id':an})
# hlsl
hground='''float idf=(float)UID; float u=frac(idf*0.61803398875); float v=frac(idf*0.38196601125); float w=frac(idf*0.754877666); float x=(u-0.5)*330.0; float y=-105.0+v*175.0; float ripple=sin(u*18.0+v*7.0)*5.0+sin(v*31.0)*3.0; float z=12.0+ripple+(w-0.5)*12.0; OutPosition=float3(x,y,z); float s=1.6+1.1*(0.5+0.5*sin(idf*1.73)); OutSpriteSize=float2(s,s);'''
hhero='''float idf=(float)UID; float q=frac(idf*0.61803398875); float r=frac(idf*0.38196601125); float t=pow(q,0.72); float ang=3.14159265*(0.12+1.22*t); float cx=105.0-205.0*t; float cy=-22.0+132.0*sin(ang); float cz=26.0+150.0*t; float rad=10.0+30.0*(1.0-t)+8.0*sin(3.14159265*t); float a=6.2831853*r; float ox=cos(a)*rad*(0.8+0.2*(1.0-t)); float oy=sin(a)*rad; float oz=(frac(idf*0.754877666)-0.5)*rad*0.7; OutPosition=float3(cx+ox,cy+oy,cz+oz); float s=1.35+2.0*(1.0-t); OutSpriteSize=float2(s,s);'''
for i,n,code in [(4,'GroundCarrierVolume',hground),(5,'HeroCurlVolume',hhero)]:
 c(i,'Niagara','set_niagara_scratch_pad_custom_hlsl',{'asset_path':asset,'module_name':n,'node_name':n+'HLSL','hlsl_code':code,'inputs':[{'name':'UID','type':'int','source_parameter':'Particles.UniqueID'}],'outputs':[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutSpriteSize','type':'vec2','target_parameter':'Particles.SpriteSize'}],'save_asset':False,'analysis_id':an})
# rates
for i,e,rate in [(6,'GroundCarrierCPU',14000.0),(7,'HeroCurlCPU',7000.0)]:
 c(i,'Niagara','set_niagara_module_input',{'asset_path':asset,'emitter_name':e,'stage':'EmitterUpdate','module_name':'SpawnRate','input_name':'Module.SpawnRate','input_type':'float','value':rate,'save_asset':False,'analysis_id':an})


