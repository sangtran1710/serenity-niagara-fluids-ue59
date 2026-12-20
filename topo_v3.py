import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'v3','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,t,a):
 return s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'NiagaraToolsets.NiagaraToolset_System','tool_name':t,'arguments':a}}}).json()
sys={'refPath':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV3.NS_DenseGroundCarrier_HeroCurlScratchV3'}
for i,e in [(2,'Grid3D_FLIP_FluidControl_Emitter'),(3,'Serenity_CurlVeils')]:
 r=c(i,'GetEmitterTopology',{'emitterRef':{'system':sys,'emitterName':e}});open(f'topo_{e}.json','w').write(json.dumps(r)); print(e, json.dumps(r)[:20000])
