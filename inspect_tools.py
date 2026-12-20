import json,requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();i=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'inspect','version':'1'}}});s.headers['Mcp-Session-Id']=i.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def root(i,name,args):return s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':name,'arguments':args}}).json()
for n in ['describe_toolset']:
 print(json.dumps(root(2,n,{'toolset_name':'Niagara'}))[:30000])
