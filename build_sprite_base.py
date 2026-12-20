import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'sprite','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(i,ts,tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':tool,'arguments':args}}}).json(); print(tool, json.dumps(r)[:1500]); return r
an='analysis-E88D125740FF34BC7B6D28B5FB01339E'; scratch='/Game/VFX/SonatFlow/Research/NS_H3_SpriteField';
c(2,'Niagara','create_niagara_system',{'asset_path':scratch,'save_asset':False,'analysis_id':an})
c(3,'Niagara','copy_niagara_emitter_instance_between_systems',{'source_asset_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster','source_emitter_name':'Serenity_CurlVeils','expected_source_emitter_handle_id':'6FFE295F4B28DA9587F3CFA8A3AEA4D8','destination_asset_path':scratch,'emitter_name':'SpriteField','save_asset':False,'analysis_id':an})
