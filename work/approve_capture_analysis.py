import requests,json,re
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'capture-approve','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
raw=open('work/create_capture_analysis.out').read(); m=re.search(r'analysis_id\\?"?: \\"?(analysis-[A-Z0-9]+)',raw)
if not m: m=re.search(r'analysis_id": "(analysis-[A-Z0-9]+)',raw)
print('id',m.group(1) if m else None)
a={'analysis_id':m.group(1),'selected_hypothesis_id':'real_world_actor_binding'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':'approve_visual_analysis','arguments':a}}}); print(r.text); open('work/approve_capture_analysis.out','w').write(r.text)
