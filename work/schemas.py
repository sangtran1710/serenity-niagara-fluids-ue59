import requests,json
u='http://127.0.0.1:8000/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
n=['NiagaraToolsets.NiagaraToolset_System.GetStackIssues','NiagaraToolsets.NiagaraToolset_System.GetSystemCompileState']
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_tools','arguments':{'tool_names':n}}}); print(r.text[:18000])
