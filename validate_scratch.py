import requests,json,os,time
u='http://127.0.0.1:19090/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'}
r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'validator','version':'1'}}});print('init',r.status_code);h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
def call(i,tool,args):
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}},timeout=180); print(tool,r.status_code); open(tool+'.scratch.json','w').write(r.text); print(r.text[:1000]); return r
asset='/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratch'
out='E:/FX Art Insane/serenity-niagara-fluids-ue59/Deliverables/ExecutorB_ScratchCapture_20261220'
os.makedirs(out,exist_ok=True)
call(2,'inspect_niagara_system',{'asset_path':asset,'max_emitters':16,'max_modules':500})
call(3,'get_niagara_stack_issues',{'asset_path':asset})
call(4,'niagara_deterministic_capture',{'asset_path':asset,'isolated_preview':True,'save_frames':True,'output_dir':out,'resolution_x':1080,'resolution_y':1440,'warmup_ticks':60,'frame_count':8,'dt':1/60,'fov_degrees':60,'lock_manual_exposure':True,'manual_exposure_ev100':0,'cleanup_temp_files':False})
call(5,'probe_niagara_simcache',{'asset_path':asset,'isolated_preview':True,'warmup_ticks':60,'dt':1/60,'occupancy_plane':'XY','occupancy_grid_dims':[16,16,1],'seam_medium_mode':'continuous_single_medium','check_optical_aperture':False})
call(6,'verify_niagara_runtime_contracts',{'asset_path':asset,'warmup_ticks':30,'black_settle_ticks':20,'verify_white_contrast':True})
