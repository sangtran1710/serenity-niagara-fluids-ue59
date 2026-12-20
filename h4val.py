import requests,json,os
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'h4val','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
out='Deliverables/H4_Validation'; os.makedirs(out,exist_ok=True); asset='/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster'
def c(ts,n,a,i):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':n,'arguments':a}}}); open(out+'/'+n+'.json','w').write(r.text); print(n,r.text[:1200]); return r
c('Niagara','probe_niagara_simcache',{'asset_path':asset,'dt':1/60,'warmup_ticks':60,'random_seed_offset':42,'occupancy_plane':'XY','occupancy_grid_dims':[16,16,1],'check_optical_aperture':False,'isolated_preview':False},2)
c('Niagara','read_niagara_gpu_sim_cache',{'asset_path':asset,'emitter_name':'Serenity_CurlVeils','dt':1/60,'step_count':30,'max_rows':128},3)
c('Niagara','verify_niagara_runtime_contracts',{'asset_path':asset,'dt':1/60,'warmup_ticks':60,'black_settle_ticks':45,'random_seed_offset':42,'verify_white_contrast':True},4)
