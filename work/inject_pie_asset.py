import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'injectpie','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal
asset=unreal.load_asset('/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08')
rows=[]
for w in unreal.EditorLevelLibrary.get_pie_worlds(True):
    for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.NiagaraActor):
        c=a.get_component_by_class(unreal.NiagaraComponent)
        if c:
            c.set_asset(asset, True)
            c.set_auto_activate(True)
            c.set_component_tick_enabled(True)
            c.activate(True)
            a.set_actor_tick_enabled(True)
            rows.append({'label':a.get_actor_label(),'asset':c.get_asset().get_path_name() if c.get_asset() else None,'active':c.is_active(),'tick':c.is_component_tick_enabled(),'actor_tick':a.is_actor_tick_enabled()})
rows"""
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text);open('work/inject_pie_asset.out','w').write(r.text)
