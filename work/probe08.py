import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','dt':1/60,'warmup_ticks':60,'random_seed_offset':42,'occupancy_plane':'XY','occupancy_grid_dims':[32,32,1],'overhang_dz_hollow_cm':12.0,'isolated_preview':True,'check_optical_aperture':False}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'probe_niagara_simcache','arguments':a}}});print(r.text[:20000])


