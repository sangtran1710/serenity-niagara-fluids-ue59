import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'lead','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script="a=[x for x in unreal.EditorLevelLibrary.get_all_level_actors() if x.get_actor_label()=='SCRATCH_ONLY_DenseGroundCarrier'][0]; a.set_actor_label('SCRATCH_ONLY_DenseGroundCarrier' ,False); str(a.get_path_name())"
a={'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':{'script':{'language':'Python','content':script}}};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}});print(r.text[:1000])

