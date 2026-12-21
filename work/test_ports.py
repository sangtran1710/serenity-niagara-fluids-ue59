import requests
for p in [8000,19090]:
 try:
  r=requests.post(f'http://127.0.0.1:{p}/mcp',json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'test','version':'1'}}},timeout=3); print(p,r.status_code,r.text[:500],r.headers)
 except Exception as e: print(p,e)
