import json,requests,time
U='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(U,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'flow2','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(U,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster','resolution_x':1920,'resolution_y':1080,'dt':1/60,'warmup_ticks':60,'frame_count':8,'capture_every_n_ticks':1,'random_seed_offset':42,'isolated_preview':False,'camera_location':{'x':-450,'y':0,'z':140},'camera_rotation':{'pitch':-17.28,'yaw':0,'roll':0},'fov_degrees':60,'save_frames':True,'output_dir':'E:/FX Art Insane/serenity-niagara-fluids-ue59/Deliverables/H2_RibbonOrdered_Memory'}
r=s.post(U,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'niagara_deterministic_capture','arguments':a}}}).json(); print(json.dumps(r['result']['structuredContent']['summary_metrics'],indent=2))


