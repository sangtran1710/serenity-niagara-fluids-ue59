import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'scratch','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(tool,args,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}});print(tool,r.text[:3000]);return r.json()
an='analysis-8D8A53134334D36BCA36238B6F48BCA7';dst='/Game/VFX/Scratch/NS_H2_CarrierLab';src='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster';
call('create_niagara_system',{'asset_path':dst,'save_asset':False,'analysis_id':an},2)
call('copy_niagara_emitter_instance_between_systems',{'source_asset_path':src,'source_emitter_name':'Serenity_CurlVeils','expected_source_emitter_handle_id':'E80E2D584BCD43976AB223A62BE05984','destination_asset_path':dst,'emitter_name':'Carrier_A','save_asset':False,'analysis_id':an},3)
