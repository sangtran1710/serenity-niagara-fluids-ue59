import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}}); print(tool,r.text[:12000]); return r
asset='/Game/VFX/SonatFlow/Research/NS_FastTrack_UnifiedField_CrestRibbon_Test'; aid='analysis-109CAC6E41C740B59A685D84E9E6294F'
c('compile_niagara_system',{'asset_path':asset,'force':True})
c('get_niagara_stack_issues',{'asset_path':asset})
c('verify_niagara_runtime_contracts',{'asset_path':asset,'color_or_texture_parameter':'User.ColorTexture','black_test_parameters':{'User.ColorTexture':[0,0,0,1]},'dt':1/60,'warmup_ticks':30,'black_settle_ticks':20,'random_seed_offset':42,'verify_white_contrast':True})
