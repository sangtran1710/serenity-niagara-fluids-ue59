import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'checkasset','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal
asset=unreal.load_asset('/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08')
{'asset':str(asset),'path':asset.get_path_name() if asset else None,'class':asset.get_class().get_name() if asset else None,'editor_world':unreal.EditorLevelLibrary.get_editor_world().get_path_name() if unreal.EditorLevelLibrary.get_editor_world() else None,'game_world':unreal.EditorLevelLibrary.get_game_world().get_path_name() if unreal.EditorLevelLibrary.get_game_world() else None}"""
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text)
