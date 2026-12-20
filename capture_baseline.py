import requests,json,os
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'evidence','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'; base='Deliverables/P25N_H2_Physics_Baseline'
os.makedirs(base,exist_ok=True)
views=[('front',1920,1080,{'x':-450,'y':0,'z':140},{'pitch':-17.28,'yaw':0,'roll':0}),('side',1920,1080,{'x':0,'y':-450,'z':140},{'pitch':-17.28,'yaw':90,'roll':0}),('vertical_3x4',1080,1440,{'x':-500,'y':0,'z':180},{'pitch':-16,'yaw':0,'roll':0})]
for i,(name,w,h,loc,rot) in enumerate(views,2):
 out=f'{base}/{name}'; os.makedirs(out,exist_ok=True)
 a={'asset_path':asset,'resolution_x':w,'resolution_y':h,'dt':1/60,'warmup_ticks':60,'frame_count':12,'capture_every_n_ticks':1,'random_seed_offset':42,'isolated_preview':True,'camera_location':loc,'camera_rotation':rot,'fov_degrees':60,'save_frames':True,'cleanup_temp_files':False,'output_dir':os.path.abspath(out)}
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'niagara_deterministic_capture','arguments':a}}}); d=r.json(); open(f'{out}/result.json','w').write(json.dumps(d,indent=2)); print(name, r.status_code, d.get('result',{}).get('structuredContent',{}).get('summary_metrics'))
