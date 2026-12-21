import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'tick2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal
sub=unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
for a in sub.get_all_level_actors():
    if a.get_actor_label()=='Research08_CaptureActor': a.destroy_actor()
asset=unreal.load_asset('/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08')
a=sub.spawn_actor_from_class(unreal.NiagaraActor,unreal.Vector(0,0,0),unreal.Rotator(0,0,0),transient=False)
a.set_actor_label('Research08_CaptureActor')
c=a.get_editor_property('niagara_component')
c.set_asset(asset,False)
tf=a.get_editor_property('primary_actor_tick'); tf.set_editor_property('start_with_tick_enabled',True); a.set_editor_property('primary_actor_tick',tf)
a.set_actor_tick_enabled(True)
c.set_component_tick_enabled(True)
c.set_tick_behavior(unreal.NiagaraTickBehavior.FORCE_TICK_LAST)
c.activate(True)
{'path':a.get_path_name(),'actor_tick':a.is_actor_tick_enabled(),'component_tick':c.is_component_tick_enabled(),'active':c.is_active(),'registered':c.is_registered(),'tick_behavior':str(c.get_editor_property('tick_behavior'))}
"""
a2={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a2}}}); print(r.text); open('work/spawn_actor_tick2.out','w').write(r.text)
