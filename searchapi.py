import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'lead','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,n):
 p={'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'search_symbols','arguments':{'pattern':n,'max_results':20,'match':'NAME'}}}
 return s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':p}).json()
for i,n in enumerate(['activate','reset_system','set_asset','NiagaraComponent.get_asset','get_bounds','EditorActorSubsystem.get_all_level_actors'],2):print(n,json.dumps(c(i,n))[:5000])
