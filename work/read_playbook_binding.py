import requests,json
u='http://127.0.0.1:19090/mcp'
s=requests.Session()
r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}})
s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id')
s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
ids=["knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Architecture/05_NiagaraParametersAndCollectionsArchitecture.md","knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraProductionPlaybook.md"]
p={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':'read_playbook_context','arguments':{'source_ids':ids,'max_characters':12000}}}}
r=s.post(u,json=p)
open('work/read_playbook_binding.out','w',encoding='utf8').write(r.text)
print(r.status_code,len(r.text))
