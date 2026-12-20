import json,requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();i=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'inspect','version':'1'}}});s.headers['Mcp-Session-Id']=i.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(i,tool,args):return s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}}).json()
for p in ['/Game/VFX/SonatFlow/Systems/NS_SonatFlow_SerenityFinalMaster','/Game/VFX/SonatFlow/Systems/NS_SonatOrganicFluidFlow','/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster']:
 o=call(2,'inspect_niagara_system',{'asset_path':p,'max_emitters':32,'max_modules':500}); print(p, json.dumps(o)[:7000])
