import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_toolset','arguments':{'toolset_name':'Knowledge'}}});x=r.json()['result']['structuredContent'];open('work/knowledge_desc.json','w').write(json.dumps(r.json()))
for t in x['tools']:
 print('\n'+t['name']); print(json.dumps(t.get('input_schema',{}),indent=2))
