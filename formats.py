import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'formats','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def cap(i,name,x,y,loc,rot):
 a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster','resolution_x':x,'resolution_y':y,'dt':1/60,'warmup_ticks':60,'frame_count':8,'capture_every_n_ticks':1,'random_seed_offset':42,'isolated_preview':False,'camera_location':loc,'camera_rotation':rot,'fov_degrees':60,'save_frames':True,'output_dir':f'E:/FX Art Insane/serenity-niagara-fluids-ue59/Deliverables/{name}'}
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'niagara_deterministic_capture','arguments':a}}}).json(); print(name,json.dumps(r['result']['structuredContent']['summary_metrics'],indent=2))
cap(2,'Baseline_3x4',1080,1440,{'x':-450,'y':0,'z':140},{'pitch':-17.28,'yaw':0,'roll':0})
cap(3,'Baseline_Side',1920,1080,{'x':0,'y':-450,'z':62},{'pitch':-2.2,'yaw':90,'roll':0})
