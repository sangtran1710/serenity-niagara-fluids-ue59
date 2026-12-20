import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h4status','version':'1'}}}); print(r.status_code); s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(i,ts,tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':tool,'arguments':args}}}); open(f'h4_{tool}.json','w').write(r.text); print(tool,r.text[:2500]); return r.json()
asset='/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField'; c(2,'Niagara','inspect_niagara_system',{'asset_path':asset,'max_emitters':16,'max_modules':500}); c(3,'VFXReview','get_niagara_compile_diagnostics',{'asset_path':asset}); c(4,'Niagara','get_niagara_stack_issues',{'asset_path':asset})
