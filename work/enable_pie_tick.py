import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'pieenable','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script='''import unreal
rows=[]
for w in unreal.EditorLevelLibrary.get_pie_worlds(True):
 for a in unreal.GameplayStatics.get_all_actors_of_class(w,unreal.NiagaraActor):
  if 'Research08' in a.get_actor_label():
   c=a.get_component_by_class(unreal.NiagaraComponent)
   try:a.set_actor_tick_enabled(True)
   except Exception as e: rows.append({'actor_set':str(e)})
   try:c.set_component_tick_enabled(True)
   except Exception as e: rows.append({'comp_set':str(e)})
   try:c.set_tick_behavior(unreal.NiagaraTickBehavior.FORCE_TICK_LAST)
   except Exception as e: rows.append({'behavior':str(e)})
   c.activate(True)
   rows.append({'label':a.get_actor_label(),'actor_tick':a.is_actor_tick_enabled(),'component_tick':c.is_component_tick_enabled(),'active':c.is_active(),'asset':c.get_asset().get_path_name() if c.get_asset() else None})
rows'''
a={'script':{'content':script,'language':'Python'}};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text);open('work/enable_pie_tick.out','w').write(r.text)
