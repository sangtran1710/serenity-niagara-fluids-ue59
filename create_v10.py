import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'v3','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def ct(i,t,a):
 return s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'NiagaraToolsets.NiagaraToolset_System','tool_name':t,'arguments':a}}},timeout=120).json()
args={'assetName':'NS_DenseGroundCarrier_HeroCurlScratchV10','assetPath':'/Game/VFX/SonatFlow/Research','templateSystem':{'refPath':'/Game/VFX/SonatFlow/Research/NS_Research_P15_CohesiveLaminarMaster_FLIP_HLSL.NS_Research_P15_CohesiveLaminarMaster_FLIP_HLSL'}}
print(json.dumps(ct(2,'CreateNiagaraSystem',args))[:5000])

