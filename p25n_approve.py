import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'approve','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'analysis_id':'analysis-B315BFC443F5D600BB1DBDBB24CD9AA8','selected_hypothesis_id':'H1_CENTERLINE_VOLUME'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':'approve_visual_analysis','arguments':a}}});open('p25n_analysis_approved.json','w').write(r.text);print(r.text[:5000])
