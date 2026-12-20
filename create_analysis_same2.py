import requests,json,sys
sys.stdout.reconfigure(encoding='utf-8')
u='http://127.0.0.1:19091/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'v4','version':'1'}}});h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def call(i,ts,tn,a):
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':tn,'arguments':a}}}); return r.json()
refs=['knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Architecture/04_SimulationStagesDeepDive.md','knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraProductionPlaybook.md','knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Architecture/05_NiagaraParametersAndCollectionsArchitecture.md']
print('read',json.dumps(call(2,'Knowledge','read_playbook_context',{'source_ids':refs,'max_characters':18000}))[:500])
# load args from existing script without execute
import ast
src=open('create_analysis_v4c.py').read(); args=ast.literal_eval(src.split('args=',1)[1].split('\nr=s.post',1)[0])
# replace refs/target
args['knowledge_refs']=refs; args['target_asset_path']='/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV4'
out=call(3,'Knowledge','create_visual_analysis',args); print(json.dumps(out)[:12000]); open('analysis_v4.json','w',encoding='utf8').write(json.dumps(out,indent=2))

