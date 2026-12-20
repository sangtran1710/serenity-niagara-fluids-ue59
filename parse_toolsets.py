import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});h['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'tool_name':'list_toolsets','arguments':{}}}})
t=r.json()['result']['content'][0]['text']; open('toolsets.txt','w',encoding='utf8').write(t)
for line in t.splitlines():
 if any(k in line.lower() for k in ['niagara','vfxforge','vfx forge','particle']): print(line)
print('len',len(t))
