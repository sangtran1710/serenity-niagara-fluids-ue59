import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'inspect','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(name,args,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':name,'arguments':args}}}).json();open(name+'.json','w').write(json.dumps(r,indent=2));return r
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'
r=c('inspect_niagara_system',{'asset_path':asset,'max_emitters':32,'max_modules':500},2)
text=r['result']['structuredContent'] if 'structuredContent' in r['result'] else None
print('keys',text.keys() if text else '')
for e in text.get('emitters',[]):
 if e['name'] in ('Serenity_CurlVeils','Serenity_TipCarriers_Test'):
  for st in e['stages']:
   print(st['stage'],len(st.get('modules',[])))
   for i,m in enumerate(st.get('modules',[])):print(i,m.get('function_name'),m.get('script_path'))

