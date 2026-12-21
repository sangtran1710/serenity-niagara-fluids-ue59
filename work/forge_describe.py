import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for tool in ['get_niagara_stack_issues','verify_niagara_runtime_contracts','compile_niagara_system']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':{}}}}); print(tool,r.text[:2000])
r=s.post(u,json={'jsonrpc':'2.0','id':3,'method':'tools/call','params':{'name':'describe_toolset','arguments':{'toolset_name':'Niagara'}}}); print(r.text[:10000])
