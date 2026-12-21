import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});o=r.json()['result'].get('structuredContent',r.json());print(tool,json.dumps(o,ensure_ascii=True,indent=2)[:12000]);return o
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06';
c('lint_niagara_hlsl_physics',{'asset_path':p,'fail_on_warnings':True,'soft_clip_vmax':150.0,'curl_frequency':1.0,'curl_gain':1.0,'domain_warp_amplitude':0.1,'domain_warp_frequency':1.0,'voxel_size':1.0,'force_sigma':0.5})
