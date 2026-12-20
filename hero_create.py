import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'hero','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-B315BFC443F5D600BB1DBDBB24CD9AA8';asset='/Game/VFX/SonatFlow/Research/NS_P25N_HeroFilledScratch';src='/Game/VFX/SonatFlow/Research/NE_P25N_OrganicCurlScratch.NE_P25N_OrganicCurlScratch'
def c(i,n,a):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}});print(n,r.text[:2200])
c(2,'create_niagara_system',{'asset_path':asset,'save_asset':False,'analysis_id':an})
for i,n in [(3,'CurlHeroGPU'),(4,'GroundCarrierGPU')]:c(i,'add_niagara_emitter',{'asset_path':asset,'source_emitter_path':src,'emitter_name':n,'save_asset':False,'analysis_id':an})
