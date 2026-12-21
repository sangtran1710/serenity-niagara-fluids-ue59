import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def c(t,a):return s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':t,'arguments':a}}}).json()
o=c('inspect_niagara_system',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','max_modules':5});t=json.loads(o['result']['content'][0]['text']);
for e in t['emitters']: print(e['name'],e['handle_id'])
