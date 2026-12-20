import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'root_v7cap','version':'1'}}});h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
a={'asset_path':'/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV7','resolution_x':810,'resolution_y':1080,'dt':1/60,'warmup_ticks':60,'frame_count':1,'capture_every_n_ticks':1,'random_seed_offset':42,'isolated_preview':True,'camera_location':{'x':-450,'y':0,'z':140},'camera_rotation':{'pitch':-17.28,'yaw':0,'roll':0},'fov_degrees':60,'save_frames':True,'output_dir':'E:/FX Art Insane/serenity-niagara-fluids-ue59/Deliverables/V7_GroundOnly_3x4'}
p={'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'niagara_deterministic_capture','arguments':a}}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':p},timeout=120);print(r.status_code);print(r.text[:12000]);open('v3_capture_result.json','w').write(r.text)






