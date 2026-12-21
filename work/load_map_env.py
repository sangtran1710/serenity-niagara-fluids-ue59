import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
code="import unreal\nunreal.EditorLevelLibrary.load_level('/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25')\nprint(unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world().get_path_name())"
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Python','tool_name':'execute_python','arguments':{'script':code,'analysis_id':__import__('os').environ['FORGE_ANALYSIS_ID']}}}}); print(r.text)

