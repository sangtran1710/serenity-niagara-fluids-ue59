import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'diag','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(n,a,f):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}}); open(f,'w').write(r.text); print(n,r.text[:5000])
c('get_niagara_stack_issues',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08'},'work/stack_issues08.out')
c('validate_niagara_system_dependencies',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','report_mode':'details','page_size':100},'work/dependencies08.out')
