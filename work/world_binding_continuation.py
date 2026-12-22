import requests,json
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'world','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script='''import unreal
reg=unreal.AssetRegistryHelpers.get_asset_registry()
assets=reg.get_assets_by_path('/Game/VFX/SonatFlow/Research',True,False)
actors=[]
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    if 'Research' in a.get_actor_label() or 'Curl' in a.get_actor_label() or 'Capture' in a.get_actor_label():
        try:
            c=a.get_component_by_class(unreal.NiagaraComponent)
            actors.append({'label':a.get_actor_label(),'path':a.get_path_name(),'tick':a.get_actor_tick_enabled(),'comp':c.get_path_name() if c else None,'active':c.is_active() if c else None,'asset':c.get_asset().get_path_name() if c and c.get_asset() else None,'ctick':c.is_component_tick_enabled() if c else None})
        except Exception as e: actors.append({'label':a.get_actor_label(),'error':str(e)})
{'level':str(unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).get_current_level()),'asset_matches':[x.object_path for x in assets if 'CurlContinuum_Research_08' in str(x.object_path)],'asset_count':len(assets),'actors':actors}'''
a={'script':{'content':script,'language':'Python'}};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text);open('work/world_binding_continuation.out','w').write(r.text)
