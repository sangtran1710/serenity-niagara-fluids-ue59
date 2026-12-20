import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'v2mods','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-B315BFC443F5D600BB1DBDBB24CD9AA8';asset='/Game/VFX/SonatFlow/Research/NS_P25N_OrganicCurlScratch'
def c(i,stage,name,idx):
 a={'asset_path':asset,'emitter_name':'GroundBridgeGPU','stage':stage,'module_name':name,'target_index':idx,'save_asset':False,'analysis_id':an}
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'create_niagara_scratch_pad_module','arguments':a}}});print(name,r.text[:3500])
c(2,'ParticleSpawn','GroundBridgeSpawn',2);c(3,'ParticleUpdate','GroundBridgeUpdate',3)
