import requests,json,os,hashlib
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'validation','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'
out='Deliverables/Validation_AfterRestart'
def call(ts,n,a,id):
 r=s.post(u,json={'jsonrpc':'2.0','id':id,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':n,'arguments':a}}}); d=r.json(); open(os.path.join(out,n+'.json'),'w').write(json.dumps(d,indent=2)); print(n, d.get('result',{}).get('structuredContent',{}).get('success')); return d
call('VFXReview','get_niagara_compile_diagnostics',{'asset_path':asset},2)
call('Niagara','get_niagara_stack_issues',{'asset_path':asset},3)
call('Niagara','inspect_niagara_system',{'asset_path':asset,'max_emitters':32,'max_modules':500},4)
call('Niagara','validate_niagara_system_dependencies',{'asset_path':asset,'report_mode':'summary','page_size':100},5)
call('Niagara','verify_niagara_runtime_contracts',{'asset_path':asset,'dt':1/60,'warmup_ticks':60,'black_settle_ticks':45,'random_seed_offset':42,'verify_white_contrast':True},6)
