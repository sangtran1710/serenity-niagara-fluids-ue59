import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'tick4','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    if a.get_actor_label()=='Research08_CaptureActor':
        c=a.get_editor_property('niagara_component')
        return {'path':a.get_path_name(),'actor_tick':a.is_actor_tick_enabled(),'component_tick':c.is_component_tick_enabled(),'active':c.is_active()}
return {'found':False}
"""
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}}); print(r.text); open('work/inspect_actor_tick4.out','w').write(r.text)
