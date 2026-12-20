import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'compare','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,t,a):return s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'NiagaraToolsets.NiagaraToolset_System','tool_name':t,'arguments':a}}}).json()
for p in ['/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratch.NS_DenseGroundCarrier_HeroCurlScratch','/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster.NS_Research_P25_IntegratedSerenityMaster']:
 for i,t in enumerate(['GetSystemCompileState','GetStackIssues'],2):
  print(p,t,json.dumps(c(i,t,{'system':{'refPath':p}}))[:5000])
