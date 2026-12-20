import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'buildscratch','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-E88D125740FF34BC7B6D28B5FB01339E'; root='/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Field_V2';
def c(i,tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}}); print(tool,r.text[:3000]); return r.json()
c(2,'create_niagara_system',{'asset_path':root,'save_asset':False,'analysis_id':an})
for k in ['Hero','Medium','Small']:
 ep=root+'_'+k+'_Emitter'; r=c(3+k.__len__(), 'create_niagara_emitter',{'asset_path':ep,'add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':an}); c(10+k.__len__(),'add_niagara_emitter',{'asset_path':root,'source_emitter_path':ep+'.'+ep.split('/')[-1],'emitter_name':'Carrier_'+k,'save_asset':False,'analysis_id':an})
