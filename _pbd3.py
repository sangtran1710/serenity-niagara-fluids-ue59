import requests,json,time
U='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(U,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'pbd','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(U,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
for v in [0.59,0.59,0.59]:
 a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster','param_name':'User.PBDCollisionRadius','param_type':'float','value':v,'save_asset':False,'analysis_id':'analysis-1D51BB5645FD54553E6FB584AAAC6044'}
 s.post(U,json={'jsonrpc':'2.0','id':int(v*100),'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_user_parameter_default','arguments':a}}})
 a2={'asset_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster','dt':1/60,'warmup_ticks':60,'random_seed_offset':42,'occupancy_plane':'XY','occupancy_grid_dims':[32,32,8],'overhang_dz_hollow_cm':4.0,'min_valid_z':-20.0,'seam_medium_mode':'continuous_single_medium','max_allowed_seam_de2000':4.5,'isolated_preview':True}
 r=s.post(U,json={'jsonrpc':'2.0','id':99+int(v*100),'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'probe_niagara_simcache','arguments':a2}}}).json();x=r['result']['structuredContent'];print(v,x.get('worst_seam_p90_cie_de2000'),x.get('occupancy_audit',{}).get('empty_fraction'),x.get('occupancy_audit',{}).get('interior_cavitation_hole_bins'))

