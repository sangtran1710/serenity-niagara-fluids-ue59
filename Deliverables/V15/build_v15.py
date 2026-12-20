import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'v15_build','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
an='analysis-E3BCF60846A1D0C1E58D45940D3F94DD';base='/Game/VFX/SonatFlow/Research/';asset=base+'NS_DenseGroundCarrier_HeroCurlScratchV15';ep=base+'NE_DenseGroundCarrier_HeroCurlScratchV15'
from pathlib import Path
import sys
root=Path(__file__).resolve().parent
def c(i,t,a):
 payload={'toolset_name':'Material' if t=='inspect_material' else 'Niagara','tool_name':t,'arguments':a}
 stem=root/f'{i}_{t}'
 stem.with_suffix('.request.json').write_text(json.dumps(payload,indent=2))
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':payload}},timeout=150)
 stem.with_suffix('.json').write_bytes(r.content)
 result=r.json()['result']
 d=result.get('structuredContent',result)
 print(i,t,str(d)[:130],flush=True)
 if result.get('isError') or d.get('success')==False: raise RuntimeError(str(d)[:600])
 return d

import time
base_dir=root
source=(root/'field_vm.hlsl').read_text()
c(1,'inspect_material',dict(asset_path='/Niagara/DefaultAssets/DefaultSpriteMaterial'))
if len(sys.argv)==1:
 c(2,'create_niagara_system',{'asset_path':asset,'save_asset':False,'analysis_id':an});c(3,'create_niagara_emitter',{'asset_path':ep,'add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':an});c(4,'add_niagara_emitter',{'asset_path':asset,'source_emitter_path':ep+'.NE_DenseGroundCarrier_HeroCurlScratchV15','emitter_name':'GroundCarrierCPU','save_asset':False,'analysis_id':an})
 for i,e,n in [(6,'GroundCarrierCPU','GroundCarrierSpawnV15')]:c(i,'create_niagara_scratch_pad_module',{'asset_path':asset,'emitter_name':e,'stage':'ParticleSpawn','module_name':n,'save_asset':False,'analysis_id':an})
 for i,e in [(10,'GroundCarrierCPU')]:c(i,'set_niagara_module_input',{'asset_path':asset,'emitter_name':e,'stage':'EmitterUpdate','module_name':'SpawnRate','input_name':'Module.SpawnRate','input_type':'float','value':60000.0,'save_asset':False,'analysis_id':an})
 for i,e in [(12,'GroundCarrierCPU')]:
  c(i,'set_niagara_module_enabled',{'asset_path':asset,'emitter_name':e,'stage':'ParticleSpawn','module_index':1,'expected_module_script_path':'/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity','enabled':False,'save_asset':False,'analysis_id':an});c(i+10,'set_niagara_module_enabled',{'asset_path':asset,'emitter_name':e,'stage':'ParticleUpdate','module_index':1,'expected_module_script_path':'/Niagara/Modules/Update/Color/Color.Color','enabled':False,'save_asset':False,'analysis_id':an});c(i+20,'set_niagara_module_enabled',{'asset_path':asset,'emitter_name':e,'stage':'ParticleUpdate','module_index':2,'expected_module_script_path':'/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity','enabled':False,'save_asset':False,'analysis_id':an})

for tone,grey in [('grey','1.0'),('color','0.0')]:
 for fmt,aspect,width in [('portrait','0.75',810),('square','1.0',1080)]:
  root=base_dir/f'{tone}_{fmt}'
  root.mkdir(exist_ok=True)
  g=source.replace('GREYVAL',grey).replace('ASPECTVAL',aspect)
  (root/'applied.hlsl').write_text(g)
  for i,n,code in [(9,'GroundCarrierSpawnV15',g)]:c(i,'set_niagara_scratch_pad_custom_hlsl',{'asset_path':asset,'module_name':n,'node_name':n+'HLSL','hlsl_code':code,'inputs':[{'name':'UID','type':'int','source_parameter':'Particles.UniqueID'}],'outputs':[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutSpriteSize','type':'vec2','target_parameter':'Particles.SpriteSize'},{'name':'OutColor','type':'color','target_parameter':'Particles.Color'},],'save_asset':False,'analysis_id':an})

  result=c(40,'compile_niagara_system',dict(asset_path=asset,force=True))
  time.sleep(1)
  assert result['compile_healthy'] and not result['outstanding_compilation'],result
  issues=c(41,'get_niagara_stack_issues',dict(asset_path=asset))
  assert issues['complete'] and not issues['error_count'],issues
  print('warnings',issues['warning_count'])
  c(42,'inspect_niagara_system',dict(asset_path=asset,max_emitters=4,max_modules=100))
  for i,label,loc,rot in [(43,'front',(0,0,435),(-90,-90,0)),(44,'side',(0,-560,225),(-18,90,0))]:
   c(i,'niagara_deterministic_capture',dict(asset_path=asset,resolution_x=width,resolution_y=1080,dt=1/60,warmup_ticks=60,frame_count=1,capture_every_n_ticks=1,random_seed_offset=42,isolated_preview=True,camera_location=dict(zip('xyz',loc)),camera_rotation=dict(zip(['pitch','yaw','roll'],rot)),fov_degrees=60,save_frames=True,output_dir=(root/label).as_posix()))