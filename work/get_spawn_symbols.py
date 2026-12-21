import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'sym','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(n):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'get_symbol','arguments':{'name':n}}}}); print(n,r.text[:4000])
for n in ['NiagaraActor','NiagaraActor.get_niagara_component','NiagaraComponent.set_asset','NiagaraComponent.activate','FXSystemComponent.activate_system','EditorActorSubsystem.get_all_level_actors']:
 c(n)
