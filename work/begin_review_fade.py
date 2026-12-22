import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'codex','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(n,a):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'VFXReview','tool_name':n,'arguments':a}}}); print(r.text); open('work/'+n+'_session.out','w').write(r.text)
c('begin_vfx_review_session',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','placement_mode':'world','transform':{'location':{'x':0,'y':0,'z':0},'rotation':{'pitch':0,'yaw':0,'roll':0},'scale':{'x':1,'y':1,'z':1}},'analysis_id':'analysis-30F4E3414035F233AC6E48A05649DAA2'})
