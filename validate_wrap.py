import requests,json,os
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'validator','version':'1'}}});h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def call(i,toolset,tool,args):
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':toolset,'tool_name':tool,'arguments':args}}},timeout=120); print(tool,r.status_code); open(tool+'.scratch.json','w').write(r.text); print(r.text[:800]); return r
asset={'refPath':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratch.NS_DenseGroundCarrier_HeroCurlScratch'}
call(2,'NiagaraToolsets.NiagaraToolset_System','GetSystemSummary',{'system':asset})
call(3,'NiagaraToolsets.NiagaraToolset_System','GetSystemCompileState',{'system':asset})
call(4,'NiagaraToolsets.NiagaraToolset_System','GetStackIssues',{'system':asset})
call(5,'NiagaraToolsets.NiagaraToolset_System','GetEmitterTopology',{'emitterRef':{'system':asset,'emitterName':'CurlFieldCPU'}})
call(6,'NiagaraToolsets.NiagaraToolset_System','GetEmitterTopology',{'emitterRef':{'system':asset,'emitterName':'GroundFieldCPU'}})
