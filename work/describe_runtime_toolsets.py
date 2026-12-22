import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'desc','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for ts in ['SceneCaptureToolset.SceneCaptureToolset','Engine.ConsoleSubsystem','EditorToolset.LevelToolset','NiagaraToolsets.NiagaraToolset_Component']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_toolsets','arguments':{'toolset_names':[ts],'include_schemas':True}}}); open('work/desc_'+ts.split('.')[0]+'.out','w').write(r.text); print('\n###',ts); print(r.text[:10000])
