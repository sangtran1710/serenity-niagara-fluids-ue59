import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'approve','version':'1'}}});h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
a={'toolset_name':'Knowledge','tool_name':'approve_visual_analysis','arguments':{'analysis_id':'analysis-E3BCF60846A1D0C1E58D45940D3F94DD','selected_hypothesis_id':'H1_CENTERLINE_VOLUME'}}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}});print(r.text)
