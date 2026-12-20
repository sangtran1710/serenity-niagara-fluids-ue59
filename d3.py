import requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'d3','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_toolset','arguments':{'toolset_name':'AssetRegistry','filter':'find_assets_by_class','include_schemas':True}}});print(r.text)
