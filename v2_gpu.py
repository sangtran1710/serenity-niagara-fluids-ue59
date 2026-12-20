import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'v2_gpu','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-B315BFC443F5D600BB1DBDBB24CD9AA8';asset='/Game/VFX/SonatFlow/Research/NS_P25N_OrganicCurlScratch'
def c(i,em):
 a={'asset_path':asset,'emitter_name':em,'sim_target':'GPUComputeSim','min':{'x':-120.0,'y':-120.0,'z':-20.0},'max':{'x':120.0,'y':120.0,'z':140.0},'analysis_id':an}
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_emitter_simulation','arguments':a}}});print(em,r.text[:4500])
c(2,'GroundBridgeGPU')
