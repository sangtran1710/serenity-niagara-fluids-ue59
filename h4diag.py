import requests,json,os,hashlib
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h4diag','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
out='Deliverables/H4_Validation'; asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'
for i,(ts,n,a) in enumerate([('VFXReview','get_niagara_compile_diagnostics',{'asset_path':asset}),('Niagara','get_niagara_stack_issues',{'asset_path':asset}),('Niagara','inspect_niagara_system',{'asset_path':asset,'max_emitters':32,'max_modules':500})],2):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':n,'arguments':a}}}); open(out+'/'+n+'.json','w').write(r.text); print(n,r.text[:800])
