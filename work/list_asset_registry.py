import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'assetlist','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal
ar=unreal.AssetRegistryHelpers.get_asset_registry()
arr=ar.get_assets_by_path('/Game',True,False)
rows=[]
for d in arr or []:
    p=str(d.package_name)
    if 'Curl' in p or 'Serenity' in p or 'Research' in p: rows.append({'pkg':p,'asset':str(d.asset_name),'class':str(d.asset_class_path)})
rows[:200]"""
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text);open('work/list_asset_registry.out','w').write(r.text)
