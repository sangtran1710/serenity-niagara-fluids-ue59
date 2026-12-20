import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); print(r.status_code,r.headers); s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for name in ['list_toolsets','list_tools','describe_toolset']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':name,'arguments':{}}}}); print(name,r.text[:1000])
