import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'p25n_scratch','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-E2879B99407B1C8A218A4DA030C5375F'
def c(i,ts,n,a):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':n,'arguments':a}}});print(n,r.text[:5000]);return r
c(2,'Niagara','create_niagara_emitter',{'asset_path':'/Game/VFX/SonatFlow/Research/NE_P25N_OrganicCurlScratch','add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':an})
c(3,'Niagara','create_niagara_system',{'asset_path':'/Game/VFX/SonatFlow/Research/NS_P25N_OrganicCurlScratch','save_asset':False,'analysis_id':an})
