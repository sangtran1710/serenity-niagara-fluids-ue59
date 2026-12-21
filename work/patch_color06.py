import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});o=r.json()['result'].get('structuredContent',r.json());print(tool,json.dumps(o,ensure_ascii=True,indent=2)[:12000]);return o
code='float3 raw=max(SampledColor.rgb,0.0); float3 pigment=raw; float fade=saturate(Fade); OutColor=float4(pigment,fade);'
c('lint_niagara_hlsl_physics',{'hlsl_code':code,'module_name':'UnifiedFieldApplyColor_Research','fail_on_warnings':True})
c('set_niagara_scratch_pad_custom_hlsl',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06','module_name':'UnifiedField Apply Color','node_name':'UnifiedFieldApplyColor','hlsl_code':code,'inputs':[{'name':'SampledColor','type':'color'},{'name':'Fade','type':'float'}],'outputs':[{'name':'OutColor','type':'color','target_parameter':'Particles.Color'}],'save_asset':True,'analysis_id':'analysis-EBB6D6CF48A6C6BE45778FBD2D145744'})
