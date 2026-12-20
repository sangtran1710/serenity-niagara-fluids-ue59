import json,requests
u='http://127.0.0.1:19090/mcp';s=requests.Session();i=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'inspect','version':'1'}}});s.headers['Mcp-Session-Id']=i.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'inspect_niagara_system','arguments':{'asset_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster','max_emitters':32,'max_modules':500}}}}).json(); open('p25_inspect.json','w').write(json.dumps(r,indent=2)); d=r['result']['structuredContent'];
for e in d['emitters']:
 print('\nEMITTER',e['name'])
 for st in e['stages']:
  for m in st.get('modules',[]):
   print(st['stage'],m.get('function_name'),m.get('script_path'))
