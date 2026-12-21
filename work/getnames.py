import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_toolset','arguments':{'toolset_name':'Niagara'}}})
open('work/niagara_desc.json','w').write(json.dumps(r.json()))
x=r.json()['result']['structuredContent']
for t in x['tools']:
 n=t['name']
 if any(k in n.lower() for k in ['clone','copy','create','system','analysis','visual','emitter','module','simulation','compile','stack','inspect']): print(n, '|', t.get('description','')[:180])
