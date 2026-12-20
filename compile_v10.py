import requests,json,datetime
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
a={'system':{'refPath':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV10.NS_DenseGroundCarrier_HeroCurlScratchV10'}}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'NiagaraToolsets.NiagaraToolset_System','tool_name':'GetSystemCompileState','arguments':a}}});print(r.text[:5000]);open('scratch_compile.json','w').write(r.text)

