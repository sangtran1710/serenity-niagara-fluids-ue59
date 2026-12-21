import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});o=r.json()['result'].get('structuredContent',r.json());print(tool,json.dumps(o,ensure_ascii=True,indent=2)[:18000]);return o
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_06'
c('compile_niagara_system',{'asset_path':p,'force':True})
c('inspect_niagara_system',{'asset_path':p})
c('inspect_niagara_script_graph',{'script_path':p+'.NS_CurlContinuum_Research_06:SP_P23_CurlVeilApplyColor'})
c('verify_niagara_runtime_contracts',{'asset_path':p,'color_or_texture_parameter':'User.ColorTexture','black_test_parameters':{'User.ColorTexture':[0,0,0,1]},'dt':1/60,'warmup_ticks':30,'black_settle_ticks':20,'random_seed_offset':42,'verify_white_contrast':True})
