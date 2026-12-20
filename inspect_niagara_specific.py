import json,requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();i=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'inspect','version':'1'}}});s.headers['Mcp-Session-Id']=i.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_toolset','arguments':{'toolset_name':'Niagara'}}}).json(); open('niagara_tools.json','w').write(json.dumps(r)); tools=r['result']['structuredContent']['tools'];
for x in tools:
 if any(k in x['name'].lower() for k in ['inspect','compile','hlsl','simcache','capture','runtime','probe','parameter_sweep','deterministic','batch']): print(x['name'], x['input_schema'])
