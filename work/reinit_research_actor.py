import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'reinit','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script='''import unreal
rows=[]
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
 if a.get_actor_label()=='Research08_PIEActor':
  c=a.get_component_by_class(unreal.NiagaraComponent); asset=unreal.load_asset('/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08')
  c.set_asset(asset,False); c.set_component_tick_enabled(True); c.set_tick_behavior(unreal.NiagaraTickBehavior.FORCE_TICK_LAST); c.reinitialize_system(); c.activate(True)
  rows.append({'active':c.is_active(),'tick':c.is_component_tick_enabled(),'asset':c.get_asset().get_path_name() if c.get_asset() else None})
rows'''
a={'script':{'content':script,'language':'Python'}};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text)
