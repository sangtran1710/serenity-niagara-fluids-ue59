import requests,json
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'pie','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'toolset_name':'EditorToolset.EditorAppToolset','tool_name':'StartPIE','arguments':{'options':{'bSimulate':True,'playMode':'PlayMode_Simulate','warmupSeconds':3.0}}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}}); print(r.text); open('work/start_pie_8000.out','w').write(r.text)
