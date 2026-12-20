import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'discover','version':'1'}}}); h['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def call(tool,args):
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'tool_name':tool,'arguments':args}}}); print('status',r.status_code); return r.json()
a=call('describe_toolsets',{'toolset_names':['NiagaraToolsets.NiagaraToolset_System'],'include_schemas':False}); open('niagara_system_desc.json','w').write(json.dumps(a,indent=2)); print(json.dumps(a)[:5000])
