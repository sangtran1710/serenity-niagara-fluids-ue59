import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'k','version':'1'}}});h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
for tn in ['describe_toolset','describe_tools']:
 a={'toolset_name':'Knowledge','filter':'analysis','include_schemas':True} if tn=='describe_toolset' else {'tool_names':['Knowledge.create_visual_analysis','Knowledge.approve_visual_analysis']}
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':tn,'arguments':a}}); print(tn,r.text[:20000])
