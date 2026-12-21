import requests,json
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'exec','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal
sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
rows=[]
for a in sub.get_all_level_actors():
    if a.get_actor_label() == 'Research08_CaptureActor':
        rows.append({'actor':a.get_path_name(),'label':a.get_actor_label(),'tick_before':a.is_actor_tick_enabled()})
        a.set_actor_tick_enabled(True)
        for c in a.get_components_by_class(unreal.NiagaraComponent):
            rows[-1]['component']=c.get_path_name()
            rows[-1]['component_before']=c.is_component_tick_enabled()
            c.set_component_tick_enabled(True)
            rows[-1]['component_after']=c.is_component_tick_enabled()
        rows[-1]['tick_after']=a.is_actor_tick_enabled()
rows
"""
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}}); print(r.text); open('work/execute_tick_enable.out','w').write(r.text)
