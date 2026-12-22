import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'d','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
for i,name in enumerate(['list_toolsets','describe_toolset']):
 r=s.post(u,json={'jsonrpc':'2.0','id':2+i,'method':'tools/call','params':{'name':name,'arguments':({'include':'all'} if name=='list_toolsets' else {'toolset_name':'Niagara'})}}); print(name,r.text[:12000])
