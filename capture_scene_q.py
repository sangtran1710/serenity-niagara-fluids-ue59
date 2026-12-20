import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'lead','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(i,t,a):return s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'SceneCaptureToolset.SceneCaptureToolset','tool_name':t,'arguments':a}}},timeout=180).json()
world={'refPath':'/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25.L_SonatFlow_ResearchStudio_P25'}
cam={'location':{'x':0,'y':460,'z':265},'rotation':{'pitch':-27.5,'yaw':-90,'roll':0},'projectionMode':'Perspective','fOV':67.40982055664062,'orthoWidth':1536}
r=c(2,'Capture',{'world':world,'camera':cam,'mode':'Lit','options':{'width':810,'height':1080,'screenPercentage':1,'visualizationSubMode':''}});print(json.dumps(r)[:20000]);open('scratch_scene_capture.json','w').write(json.dumps(r))

