import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'});r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/list','params':{}}); d=r.json();
for x in d.get('result',{}).get('tools',[]):
 if 'niagara' in x['name'].lower() or 'vfx' in x['name'].lower(): print(x['name'])
print('count',len(d.get('result',{}).get('tools',[])))
