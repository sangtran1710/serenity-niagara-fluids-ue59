import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'diag','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_P25N_OrganicCurlScratch'
for i,ts,n in [(2,'Niagara','compile_niagara_system'),(3,'VFXReview','get_niagara_compile_diagnostics'),(4,'Niagara','get_niagara_stack_issues')]:
 a={'asset_path':asset,'force':True} if n=='compile_niagara_system' else {'asset_path':asset}
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':n,'arguments':a}}});open(f'p25n_{n}.json','w').write(r.text); print(n,r.text[:7000])
