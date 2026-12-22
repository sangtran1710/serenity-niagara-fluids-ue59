import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'codex','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':tool,'arguments':args}}}); print(r.text); open('work/knowledge_'+tool+'_now.out','w').write(r.text); return r
c('search_playbook',{'query':'Niagara curl advection Lagrangian particles divergence free velocity field visual review camera capture','scope':'curated','max_results':5})
