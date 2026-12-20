import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'inspect','version':'1'} }},timeout=20); print(r.status_code,r.headers.get('Mcp-Session-Id')); sid=r.headers['Mcp-Session-Id']; h['Mcp-Session-Id']=sid
s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'},timeout=20)
def call(i,name,args):
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':name,'arguments':args}},timeout=60); print(r.status_code); return r.json()
print(json.dumps(call(2,'describe_toolset',{'toolset_name':'Niagara','include_schemas':True}))[:30000])

