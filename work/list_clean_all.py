import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'allclean','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','emitter_name':'Serenity_CurlVeils_Clean','max_modules':50,'max_inputs_per_module':1}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'get_niagara_module_inputs','arguments':a}}});d=json.loads(r.json()['result']['content'][0]['text']);
for st in d['emitters'][0]['stages']:
 print(st['stage'],[(x['function_name'],x['script_path'],x['enabled']) for x in st['modules']])
