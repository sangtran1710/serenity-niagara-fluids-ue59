import requests,json,os
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'fresh','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'; out='Deliverables/Carrier_Validation'; os.makedirs(out,exist_ok=True)
def cap(name,w,h,loc=(-450,0,140),rot=(-17.28,0,0)):
 a={'asset_path':asset,'resolution_x':w,'resolution_y':h,'dt':1/60,'warmup_ticks':60,'frame_count':12,'capture_every_n_ticks':1,'random_seed_offset':42,'isolated_preview':False,'camera_location':{'x':loc[0],'y':loc[1],'z':loc[2]},'camera_rotation':{'pitch':rot[0],'yaw':rot[1],'roll':rot[2]},'fov_degrees':60,'save_frames':True,'cleanup_temp_files':False,'output_dir':os.path.join(out,name)}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'niagara_deterministic_capture','arguments':a}}}); open(out+'/'+name+'_capture.json','w').write(r.text); print(name,r.text[:1000])
cap('Fresh_1x1_Active',1080,1080); cap('Fresh_3x4_Active',1080,1440)

