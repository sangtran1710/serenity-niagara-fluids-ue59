import requests,json
u='http://127.0.0.1:8000/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for n in ['NiagaraToolsets.NiagaraToolset_System','NiagaraToolsets.NiagaraToolset_Assets','NiagaraToolsets.NiagaraToolset_Info']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_toolsets','arguments':{'toolset_names':[n], 'include_schemas':False}}}); open('work/'+n.split('.')[-1]+'.txt','w').write(r.text); print(n,len(r.text))
