import requests,json
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'inspect','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script='''import unreal, json
asset=unreal.load_asset("/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08")
out={"asset":str(asset),"class":asset.get_class().get_name() if asset else None}
for p in asset.get_editor_property_names():
 try:
  v=asset.get_editor_property(p)
  if "user" in str(p).lower() or "variable" in str(p).lower() or "data" in str(p).lower(): out[str(p)]=str(v)
 except Exception: pass
out["dir"]=[x for x in dir(asset) if "user" in x.lower() or "variable" in x.lower() or "emitter" in x.lower()][:100]
out'''
a={'script':{'content':script,'language':'Python'}};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}});print(r.text)
