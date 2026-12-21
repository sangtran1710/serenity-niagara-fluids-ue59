import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(name,args,toolset='Niagara'):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':toolset,'tool_name':name,'arguments':args}}}); print(r.text[:30000]); return r.json()
call('inspect_niagara_system',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_Scratch_UnifiedField_CrestRibbon'})
