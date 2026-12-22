import requests,json,re
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'all','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}});r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'list_toolsets','arguments':{}}}); txt=json.loads(r.text)['result']['content'][0]['text'];
for line in txt.splitlines():
 if re.search('Play|PIE|Game|Session|Viewport',line,re.I): print(line[:500])
