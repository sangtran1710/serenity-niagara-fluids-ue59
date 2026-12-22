import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'assetreg','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for pat in ['AssetRegistryHelpers','get_assets_by_path','get_assets_by_package_name','get_all_assets']:
 a={'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'search_symbols','arguments':{'pattern':pat,'max_results':30,'match':'NAME'}}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}});print(pat,r.text[:4000])
