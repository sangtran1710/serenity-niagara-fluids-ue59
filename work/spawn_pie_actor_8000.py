import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'pieprep','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal
sub=unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
for a in sub.get_all_level_actors():
    if a.get_actor_label()=='Research08_PIEActor': a.destroy_actor()
asset=unreal.load_asset('/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08')
a=sub.spawn_actor_from_class(unreal.NiagaraActor, unreal.Vector(0,0,0), unreal.Rotator(0,0,0), transient=False)
a.set_actor_label('Research08_PIEActor')
c=a.get_editor_property('niagara_component')
c.set_asset(asset,False)
c.set_editor_property('auto_activate',True)
c.activate(True)
{'actor':a.get_path_name(),'component':c.get_path_name(),'auto_activate':c.get_editor_property('auto_activate'),'active':c.is_active()}
"""
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}}); print(r.text); open('work/spawn_pie_actor_8000.out','w').write(r.text)
