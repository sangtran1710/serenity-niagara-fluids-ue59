import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'q','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(name,args,id=2):
 r=s.post(u,json={'jsonrpc':'2.0','id':id,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':name,'arguments':args}}}); print(r.text)
call('inspect_niagara_system',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'})
