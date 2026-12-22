import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'readactor','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script='''import unreal
out=[]
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
 if a.get_actor_label()=='Research08_PIEActor':
  c=a.get_component_by_class(unreal.NiagaraComponent)
  row={'actor':a.get_path_name(),'component':c.get_path_name() if c else None,'active':c.is_active() if c else None,'ctick':c.is_component_tick_enabled() if c else None,'asset':c.get_asset().get_path_name() if c and c.get_asset() else None}
  for name in ['primary_actor_tick','tick_enabled','can_ever_tick']:
   try: row[name]=str(a.get_editor_property(name))
   except Exception as e: row[name]='ERR:'+str(e)
  out.append(row)
out'''
a={'script':{'content':script,'language':'Python'}};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text);open('work/read_actor_binding.out','w').write(r.text)
