import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'hlsl','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
an='analysis-B315BFC443F5D600BB1DBDBB24CD9AA8';asset='/Game/VFX/SonatFlow/Research/NS_P25N_OrganicCurlScratch'
def call(i,n,a):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':n,'arguments':a}}});print(n,r.text[:3000]);return r
call(2,'create_niagara_scratch_pad_module',{'asset_path':asset,'emitter_name':'CurlVolumeGPU','stage':'ParticleSpawn','module_name':'CurlCenterlineSpawn','target_index':2,'save_asset':False,'analysis_id':an})
call(3,'create_niagara_scratch_pad_module',{'asset_path':asset,'emitter_name':'CurlVolumeGPU','stage':'ParticleUpdate','module_name':'CurlCenterlineUpdate','target_index':3,'save_asset':False,'analysis_id':an})
