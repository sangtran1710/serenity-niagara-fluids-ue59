import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'codex','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'VFXReview','tool_name':tool,'arguments':args}}}); print(r.text); open('work/'+tool+'_review_now.out','w').write(r.text)
c('analyze_niagara_bounds',{'review_session_id':'6E899F104AF40DD8161B29A86646738C','duration_seconds':0.5,'sample_count':12,'padding':0.2})
