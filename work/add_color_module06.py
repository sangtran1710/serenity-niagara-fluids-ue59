import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});o=r.json()['result'].get('structuredContent',r.json());print(tool,json.dumps(o,ensure_ascii=True,indent=2)[:12000]);return o
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06';a='analysis-EBB6D6CF48A6C6BE45778FBD2D145744';e='Serenity_CurlVeils'
c('create_niagara_scratch_pad_module',{'asset_path':p,'emitter_name':e,'stage':'ParticleUpdate','module_name':'ResearchColorContract','target_index':6,'sample_add_graph':False,'save_asset':True,'analysis_id':a})
code='float3 raw=max(SampledColor.rgb,0.0); float fade=saturate(Fade); OutColor=float4(raw,fade);'
c('set_niagara_scratch_pad_custom_hlsl',{'asset_path':p,'module_name':'ResearchColorContract','node_name':'ResearchColorContractHlsl','hlsl_code':code,'inputs':[{'name':'SampledColor','type':'color','source_parameter':'Particles.Color'},{'name':'Fade','type':'float','source_parameter':'Particles.PhaseLife'}],'outputs':[{'name':'OutColor','type':'color','target_parameter':'Particles.Color'}],'save_asset':True,'analysis_id':a})
c('inspect_niagara_system',{'asset_path':p})
