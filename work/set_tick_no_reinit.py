import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'tickread','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script='''import unreal
rows=[]
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
 if a.get_actor_label()=='Research08_PIEActor':
  c=a.get_component_by_class(unreal.NiagaraComponent)
  try:c.set_tick_behavior(unreal.NiagaraTickBehavior.FORCE_TICK_LAST)
  except Exception as e:rows.append({'set_behavior':str(e)})
  try:c.set_component_tick_enabled(True)
  except Exception as e:rows.append({'set_comp':str(e)})
  try:a.set_actor_tick_enabled(True)
  except Exception as e:rows.append({'set_actor':str(e)})
  rows.append({'actor_tick':a.is_actor_tick_enabled(),'component_tick':c.is_component_tick_enabled(),'active':c.is_active(),'behavior':str(c.get_editor_property('tick_behavior'))})
rows'''
a={'script':{'content':script,'language':'Python'}};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text)
