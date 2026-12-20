import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'oldinspect','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for path in ['/Game/VFX/SonatFlow/Systems/NS_SonatFlow_SerenityFinalMaster','/Game/VFX/SonatFlow/Research/NS_P23_HybridSerenityMaster','/Game/VFX/SonatFlow/Research/NS_P24_SerenityGalleryPolish']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'inspect_niagara_system','arguments':{'asset_path':path,'max_emitters':64,'max_modules':1000}}}});open(path.split('/')[-1]+'.json','w').write(r.text)
 try:
  t=r.json()['result']['structuredContent'];print(path,[(e['name'],[(st['stage'],[m.get('function_name') for m in st.get('modules',[])]) for st in e.get('stages',[])]) for e in t.get('emitters',[])])
 except:print(path,'fail')
