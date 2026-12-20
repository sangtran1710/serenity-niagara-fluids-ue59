import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
for i,e in enumerate(['CurlFieldCPU','GroundFieldCPU'],2):
 a={'rendererRef':{'system':{'refPath':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratch.NS_DenseGroundCarrier_HeroCurlScratch'},'emitterName':e,'rendererIndex':0}}
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'NiagaraToolsets.NiagaraToolset_System','tool_name':'GetRendererData','arguments':a}}}); print(e,r.text[:5000]);open('renderer_'+e+'.json','w').write(r.text)
