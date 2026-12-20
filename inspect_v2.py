import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'v3','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,t,a):
 p={'name':'call_tool','arguments':{'toolset_name':'NiagaraToolsets.NiagaraToolset_System','tool_name':t,'arguments':a}};return s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':p}).json()
asset={'refPath':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV2.NS_DenseGroundCarrier_HeroCurlScratchV2'}
print(json.dumps(c(2,'GetSystemSummary',{'system':asset}))[:15000]);
for i,e in enumerate(['CurlFieldCPU','GroundFieldCPU'],3): print(e,json.dumps(c(i,'GetEmitterTopology',{'emitterRef':{'system':asset,'emitterName':e}}))[:40000])
