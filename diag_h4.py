import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'diag','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(ts,tn,args,id):
 r=s.post(u,json={'jsonrpc':'2.0','id':id,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':tn,'arguments':args}}}); print(r.status_code); open(tn+'.json','w').write(r.text); print(r.text[:2000])
asset='/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField'
call('VFXReview','get_niagara_compile_diagnostics',{'asset_path':asset},2)
call('VFXReview','get_niagara_stack_issues',{'asset_path':asset},3)
call('Niagara','inspect_niagara_system',{'asset_path':asset,'max_emitters':32,'max_modules':500},4)
