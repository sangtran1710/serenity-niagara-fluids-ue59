import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal\nfor p in [unreal.NiagaraSystem, unreal.NiagaraEmitter, unreal.NiagaraNodeFunctionCall, unreal.NiagaraScript]:\n print('CLASS',p.__name__)\n print([x for x in dir(p) if 'emitter' in x.lower() or 'script' in x.lower() or 'graph' in x.lower() or 'node' in x.lower() or 'handle' in x.lower()][:100])\n"""
a={'script':script,'analysis_id':'analysis-EBB6D6CF48A6C6BE45778FBD2D145744'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Python','tool_name':'execute_python','arguments':a}}});print(r.text[:12000])
