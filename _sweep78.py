import json,requests,time
U='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(U,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'camera-sweep','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(U,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
P='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'
for x in [-450,-425,-400]:
 a={'asset_path':P,'resolution_x':1920,'resolution_y':1080,'dt':1/60,'warmup_ticks':60,'frame_count':8,'capture_every_n_ticks':1,'random_seed_offset':42,'isolated_preview':False,'camera_location':{'x':x,'y':0,'z':140},'camera_rotation':{'pitch':-17.28,'yaw':0,'roll':0},'fov_degrees':78,'save_frames':False}
 r=s.post(U,json={'jsonrpc':'2.0','id':x,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'niagara_deterministic_capture','arguments':a}}}).json(); m=r['result']['structuredContent']['summary_metrics']; print(x,json.dumps(m))

