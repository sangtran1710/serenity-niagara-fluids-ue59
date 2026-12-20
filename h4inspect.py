import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h4inspect','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField','max_emitters':16,'max_modules':500};r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'inspect_niagara_system','arguments':a}}}); open('h4_inspect.json','w').write(r.text); d=r.json()['result']['structuredContent'];
for e in d['emitters']:
 print(e['name'],e['handle_id'],e['sim_target']);
 for st in e['stages']:
  print(' ',st['stage'],[(m['function_name'],m['script_path']) for m in st.get('modules',[])])
