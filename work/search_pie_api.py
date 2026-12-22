import requests,json
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'search','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for pat in ['get_game_world|PIE','NiagaraActor','spawn_actor','set_world']:
 a={'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'search_symbols','arguments':{'pattern':pat,'max_results':30,'match':'NAME'}}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}}); print('\n',pat,r.text[:5000])
