import requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'desc','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
a={'toolset_name':'Niagara','tool_name':'remove_niagara_module'};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_tool','arguments':a}});print(r.text)
