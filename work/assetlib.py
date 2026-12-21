import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{},'version':'1'}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal\nprint([x for x in dir(unreal.EditorAssetLibrary) if 'load' in x.lower() or 'unload' in x.lower() or 'delete' in x.lower()])\n"""
a={'script':script,'analysis_id':'analysis-EBB6D6CF48A6C6BE45778FBD2D145744'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Python','tool_name':'execute_python','arguments':a}}});print(r.text[:8000])
