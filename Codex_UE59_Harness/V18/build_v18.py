"""Run in a UE 5.9 Forge session. Edits only the separate scratch system."""
from forge import *
asset=base+'NS_Scratch_V18_FoldedCurrents'
em='Serenity_CurlVeils'
def n(k,**kw):
    return call('Niagara',k,dict(asset_path=asset,**kw))
def edit(k,**kw):
    result=n(k,analysis_id=aid,save_asset=False,**kw)
    assert result.get('success'),result
    print(k,kw.get('module_name',kw.get('param_name','')),flush=True)
def module(suffix,code,inputs,outputs):
    def pins(spec,key):
        return [dict(name=a,type=b,**{key:c}) for a,b,c in (p.split(':') for p in spec.split())]
    edit('set_niagara_scratch_pad_custom_hlsl',module_name='SP_P23_CurlVeil'+suffix,
         node_name='P23CurlVeil'+suffix,hlsl_code=code,inputs=pins(inputs,'source_parameter'),outputs=pins(outputs,'target_parameter'))

py(f"""assert unreal.SystemLibrary.get_engine_version().startswith('5.9.')
if not unreal.EditorAssetLibrary.does_asset_exist('{asset}'):
    assert unreal.EditorAssetLibrary.duplicate_asset('{base}NS_Scratch_V17_3DCurl_Lagrangian','{asset}')
a=unreal.load_asset('{asset}')
a.set_editor_property('warmup_time',0.0)
assert a.get_editor_property('warmup_tick_count')==0""")
system=n('inspect_niagara_system')
assert len(system['emitters'])==1 and system['emitters'][0]['name']==em
modules=[m['function_name'] for st in system['emitters'][0]['stages'] for m in st['modules']]
if 'SpawnBurst_Instantaneous' not in modules:
    edit('add_niagara_module',emitter_name=em,stage='EmitterUpdate',module_script_path='/Niagara/Modules/Emitter/SpawnBurst_Instantaneous.SpawnBurst_Instantaneous')
edit('set_niagara_module_input',emitter_name=em,stage='EmitterUpdate',module_name='SpawnBurst_Instantaneous',input_name='Module.Spawn Count',input_type='int',value=525696)
def source(name):
    return Path(__file__).with_name(name+'.hlsl').read_text(encoding='utf-8-sig')
volume=source('volume')+'\n'
assert n('get_niagara_texture_user_parameter',param_name='User.ColorTexture')['texture_path'].split('.')[0]==tex
edit('set_niagara_renderer_property',emitter_name=em,renderer_index=0,property_name='MotionVectorSetting',value='Precise')
edit('set_niagara_emitter_simulation',emitter_name=em,sim_target='GPUComputeSim',min=dict(x=-320,y=-320,z=-80),max=dict(x=320,y=320,z=320),apply_system_fixed_bounds=True)
for param,v in dict(BoxHalfExtentX=120.,BoxHalfExtentY=160.,GrainSize=1.24,ColorMode=2.).items():
    edit('set_niagara_user_parameter_default',param_name='User.'+param,param_type='float',value=v)
edit('set_niagara_module_input',emitter_name=em,stage='EmitterUpdate',module_name='SpawnRate',input_name='Module.SpawnRate',input_type='float',value=145000.)
common='OwnerPos:position:Engine.Owner.Position FloorZ:float:User.FloorZ HX:float:User.BoxHalfExtentX HY:float:User.BoxHalfExtentY'
module('Spawn',volume+source('spawn'),common+' UID:int:Particles.UniqueID TimeIn:float:System.Age Grain:float:User.GrainSize Ground:float:User.GroundDepthWave',"""
OutPos:position:Particles.Position OutPrevPos:position:Particles.Previous.Position OutVel:vec3:Particles.Velocity
OutSpawnUV:vec2:Particles.SpawnUV OutLifetime:float:Particles.Lifetime OutPhaseLife:float:Particles.PhaseLife
OutVeilData:vec4:Particles.P23VeilData OutSpriteSize:vec2:Particles.SpriteSize""")
module('Update',volume+source('update'),common+"""
UID:int:Particles.UniqueID Dt:float:Engine.DeltaTime TimeIn:float:System.Age PosIn:position:Particles.Position UVIn:vec2:Particles.SpawnUV
AgeIn:float:Particles.Age LifeIn:float:Particles.Lifetime DataIn:vec4:Particles.P23VeilData AliveIn:bool:DataInstance.Alive
Hero:float:User.HeroFormationScale Ground:float:User.GroundDepthWave Curl:float:User.OverhangCurl
Grain:float:User.GrainSize FadeScale:float:User.FadeOutDurationScale""","""
OutPos:position:Particles.Position OutPrevPos:position:Particles.Previous.Position OutVel:vec3:Particles.Velocity
OutSpawnUV:vec2:Particles.SpawnUV OutSampleUV:vec2:SampleTexture.UV OutSpriteSize:vec2:Particles.SpriteSize
OutVeilData:vec4:Particles.P23VeilData OutAlive:bool:DataInstance.Alive OutPhaseLife:float:Particles.PhaseLife""")
module('ApplyColor',source('pigment'),"""SampledColor:color:Particles.Color Mode:float:User.ColorMode DataIn:vec4:Particles.P23VeilData
Contrast:float:User.MineralGrainContrast Fade:float:Particles.PhaseLife""","OutColor:color:Particles.Color")
r=write('compile18',n('compile_niagara_system',force=True))
i=write('issues18',n('get_niagara_stack_issues'))
print(r.get('compile_healthy'),str(r.get('errors'))[:500],str(i)[:650])
assert r.get('compile_healthy') and not r.get('errors') and i['error_count']==0
py(f"""assert unreal.EditorAssetLibrary.save_loaded_asset(unreal.load_asset('{asset}'),False)""")
