import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,n,a):
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'tool_name':n,'arguments':a}}}); return r.json()
r=c(2,'describe_tools',{'tool_names':['NiagaraToolsets.NiagaraToolset_System.GetSystemSummary','NiagaraToolsets.NiagaraToolset_System.CreateNiagaraSystem']}); print(json.dumps(r)[:20000])
