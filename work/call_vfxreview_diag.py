import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'codex','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def call(tool,args):
 p={'toolset_name':'VFXReview','tool_name':tool,'arguments':args}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':p}})
 print(r.text); open('work/'+tool+'_now.out','w').write(r.text)
call('get_niagara_compile_diagnostics',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08'})
