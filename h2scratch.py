import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h2scratch','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}});
 print(n, r.text[:3000]); return r
analysis='analysis-ADB6D834461C498E8B4E74914D5D2136'
call('create_niagara_system',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Test','save_asset':False,'analysis_id':analysis},2)
call('create_niagara_emitter',{'asset_path':'/Game/VFX/SonatFlow/Research/NE_H2_Carrier_Test','add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':analysis},3)
call('add_niagara_emitter',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Test','source_emitter_path':'/Game/VFX/SonatFlow/Research/NE_H2_Carrier_Test.NE_H2_Carrier_Test','emitter_name':'H2_Carrier','save_asset':False,'analysis_id':analysis},4)
call('inspect_niagara_system',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Test'},5)
