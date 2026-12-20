import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session();
try:
 r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'recovery','version':'1'}},},timeout=10); print('init',r.status_code,r.headers.get('Mcp-Session-Id')); print(r.text[:500]);
 if r.ok:
  s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}},timeout=10); print('mcp live')
except Exception as e: print('ERR',e)
