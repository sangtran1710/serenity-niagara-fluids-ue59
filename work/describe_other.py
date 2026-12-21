import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for ts in ['Python','VFXAssets']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'describe_toolset','params':{'toolset_name':ts}})
 print(ts,r.text[:10000])
