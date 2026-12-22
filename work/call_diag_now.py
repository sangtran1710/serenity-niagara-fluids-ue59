import requests,json,sys
u='http://127.0.0.1:19090/mcp'; s=requests.Session();
r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'codex','version':'1'}}}); print('init',r.status_code,r.text[:200]); s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def call(name,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':name,'arguments':args}}); print(r.text); return r
call('get_niagara_compile_diagnostics',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08'})
