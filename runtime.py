import requests,json,os
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'runtime','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'
for i,(n,a) in enumerate([('verify_niagara_runtime_contracts',{'asset_path':asset,'dt':1/60,'warmup_ticks':60,'black_settle_ticks':45,'random_seed_offset':42,'verify_white_contrast':True})],2):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}});open('Deliverables/Validation_AfterRestart/'+n+'.json','w').write(r.text);print(r.text[:5000])
