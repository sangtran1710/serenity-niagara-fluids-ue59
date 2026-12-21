import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(tool,args,ts='Knowledge'):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':tool,'arguments':args}}});
 out=r.json()['result'].get('structuredContent',r.json()); print(json.dumps(out,ensure_ascii=True,indent=2)[:5000]); return out
ids=[
'knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Architecture/04_SimulationStagesDeepDive.md',
'knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Modules/04_SolversAndCollisionModules.md',
'knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Evidence/EvidenceSummary.md',
'knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Progress.md']
call('read_playbook_context',{'source_ids':ids,'max_characters':22000})
