import requests,json
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'inspectpie','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal
rows=[]
for w in unreal.EditorLevelLibrary.get_pie_worlds(True):
    rows.append({'world':w.get_path_name()})
    for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.NiagaraActor):
        c=a.get_component_by_class(unreal.NiagaraComponent)
        rows.append({'actor':a.get_actor_label(),'path':a.get_path_name(),'loc':str(a.get_actor_location()),'active':c.is_active() if c else None,'tick':c.is_component_tick_enabled() if c else None,'asset':c.get_asset().get_path_name() if c and c.get_asset() else None,})
rows"""
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text);open('work/inspect_pie_runtime.out','w').write(r.text)



