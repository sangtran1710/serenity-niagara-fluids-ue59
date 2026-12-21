import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});
 out=r.json()['result'].get('structuredContent',r.json()); print(tool,json.dumps(out,ensure_ascii=True,indent=2)[:12000]); return out
analysis='analysis-EBB6D6CF48A6C6BE45778FBD2D145744'
dest='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_01'
c('create_niagara_system',{'asset_path':dest,'save_asset':True,'analysis_id':analysis})
c('copy_niagara_emitter_instance_between_systems',{'source_asset_path':'/Game/VFX/SonatFlow/Research/NS_Scratch_UnifiedField_CrestRibbon','source_emitter_name':'Serenity_CurlVeils','expected_source_emitter_handle_id':'6FFE295F4B28DA9587F3CFA8A3AEA4D8','destination_asset_path':dest,'emitter_name':'Serenity_CurlContinuum_01','save_asset':True,'analysis_id':analysis})
c('inspect_niagara_system',{'asset_path':dest})
