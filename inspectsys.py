import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def ct(i,n,a):
 return s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'tool_name':n,'arguments':a}}}).json()
r=ct(2,'describe_toolsets',{'toolset_names':['NiagaraToolsets.NiagaraToolset_System'], 'include_schemas':True});open('niagara_system_schema.json','w',encoding='utf8').write(json.dumps(r,indent=2));print(json.dumps(r)[:30000])
