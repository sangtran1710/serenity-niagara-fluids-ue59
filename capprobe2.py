import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'lead','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,t,a):return s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'SceneCaptureToolset.SceneCaptureToolset','tool_name':t,'arguments':a}}}).json()
print(json.dumps(c(2,'ListModes',{'bIncludeUnavailable':False}))[:10000]);print(json.dumps(c(3,'ListViews',{'world':{'refPath':'/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25.L_SonatFlow_ResearchStudio_P25'}}))[:10000])

