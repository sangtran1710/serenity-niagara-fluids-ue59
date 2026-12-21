import requests,json
for port in [19090,8000]:
 try:
  r=requests.post(f'http://127.0.0.1:{port}/mcp',json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}},timeout=10)
  print(port,r.status_code,r.text[:800])
 except Exception as e: print(port,type(e).__name__,e)
