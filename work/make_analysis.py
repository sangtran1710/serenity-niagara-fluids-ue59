import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':tool,'arguments':args}}}); return r.json()['result'].get('structuredContent',r.json())
q=c('search_playbook',{'query':'Niagara GPU particle ribbon layered folds organic fluid meso detail','scope':'curated','max_results':3}); print(json.dumps(q)[:5000]);
