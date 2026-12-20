"""Run in a UE 5.9 Forge session. Edits only the separate scratch system."""
from forge import *
asset=base+'NS_Scratch_V16_GPU_DenseContinuum'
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
assert not unreal.EditorAssetLibrary.does_asset_exist('{asset}'), 'Only rebuild on a fresh checkout without V16'
assert unreal.EditorAssetLibrary.duplicate_asset('{master}','{asset}')""")
systems=n('inspect_niagara_system')['emitters']
if len(systems)==2:
    old,carrier=systems
    assert old['name']=='Grid3D_FLIP_FluidControl_Emitter' and carrier['name']==em
    edit('remove_niagara_emitter',emitter_name=old['name'],expected_emitter_handle_id=old['handle_id'])
assert n('get_niagara_texture_user_parameter',param_name='User.ColorTexture')['texture_path'].split('.')[0]==tex
edit('set_niagara_emitter_simulation',emitter_name=em,sim_target='GPUComputeSim',min=dict(x=-320,y=-320,z=-80),max=dict(x=320,y=320,z=320),apply_system_fixed_bounds=True)
for param,v in dict(BoxHalfExtentX=120.,BoxHalfExtentY=160.,GrainSize=1.32,ColorMode=2.).items():
    edit('set_niagara_user_parameter_default',param_name='User.'+param,param_type='float',value=v)
edit('set_niagara_module_input',emitter_name=em,stage='EmitterUpdate',module_name='SpawnRate',input_name='Module.SpawnRate',input_type='float',value=252000.)
common='OwnerPos:position:Engine.Owner.Position FloorZ:float:User.FloorZ HX:float:User.BoxHalfExtentX HY:float:User.BoxHalfExtentY'
module('Spawn',r"""
// A scrambled stratified sequence through the bed and its depth.
uint id16=(uint)UID;
uint cell16=(id16*133633u)%307200u;
uint3 rnd=uint3(id16,id16+123441u,id16+82531u)*747796405u+2891336453u;
rnd=((rnd>>((rnd>>28u)+4u))^rnd)*277803737u;
float3 jitter=float3(rnd^(rnd>>22u))*2.3283064365386963e-10;
float2 q=(float2(cell16%480u,cell16/480u)+jitter.xy)/float2(480.,640.);
float depth=jitter.z;
OutVeilData=float4(2.*q-1.,depth,frac(jitter.x*71.67+jitter.y*9.1));
OutSpawnUV=q;
OutPos=OwnerPos+float3(OutVeilData.xy*float2(HX,HY),FloorZ);
OutPrevPos=OutPos;
OutVel=float3(0.,0.,0.);
OutLifetime=6.5;
OutPhaseLife=0.;
OutSpriteSize=float2(0.,0.);
""",common+' UID:int:Particles.UniqueID',"""
OutPos:position:Particles.Position OutPrevPos:position:Particles.Previous.Position OutVel:vec3:Particles.Velocity
OutSpawnUV:vec2:Particles.SpawnUV OutLifetime:float:Particles.Lifetime OutPhaseLife:float:Particles.PhaseLife
OutVeilData:vec4:Particles.P23VeilData OutSpriteSize:vec2:Particles.SpriteSize""")
module('Update',r"""
// Advect material parcels in a moving curvilinear volume.
// Compact rotating streams transport the foot, interior and skin together.
float t=TimeIn-6.5;
float2 q=DataIn.xy;
float d=DataIn.z;
float2 ext=float2(HX,HY);
float scale=min(HX,HY);
float2 p=q*ext/scale;
float2 r1=p-float2(-.23+.11*sin(.7*t),.42+.12*cos(.38*t));
float2 r2=p-float2(.32+.10*cos(.82*t),-.36+.1*sin(.58*t));
float2 r3=p-float2(-.52,-.64);
float2 swirl=r1*(.51*exp(-4.*dot(r1,r1)))-r2*(.66*exp(-5.*dot(r2,r2)))+r3*(.8*exp(-12.*dot(r3,r3)));
float2 flow=float2(-swirl.y,swirl.x)+.012*float2(cos(6.*p.y+t),sin(7.*p.x-t));
float edge=smoothstep(0.,.22,1.-max(abs(q.x),abs(q.y)));
q+=Dt*flow*scale/ext*edge*(.62+.38*d);
float x=q.x, y=q.y;
float n=.038*sin(8.*x+6.*y-.75*t)+.016*sin(13.*y-11.*x+.86*t);
float axis=-.065+.35*sin(4.32*y-.47*t+.52)+.086*sin(7.1*y+.66*t)+n;
float along=y-.085*sin(.76*t);
float h=x-axis;
float w=.177+.055*sin(4.7*y+.8*t);
float band=exp(-h*h/(w*w))*exp(-2.55*along*along);
float spur=exp(-95.*h*h-54.*(along-.235)*(along-.235));
float shoulder=y+.36+.29*sin(3.85*x+.63*t)+n;
float lower=exp(-52.*shoulder*shoulder-4.8*(x+.29)*(x+.29));
float flank=x-.59-.125*cos(7.*y-.62*t)-n;
float side=exp(-73.*flank*flank-6.2*(y-.22)*(y-.22));
float upper=y-.66-.105*sin(5.2*x-.93*t)-n;
float roll=exp(-89.*upper*upper-5.*(x+.44)*(x+.44));
float lift=(band*(.46+.09*sin(.98*t+3.*y))+.32*spur+.32*lower+.27*side+.19*roll)*Hero*edge;
float ripples=.023*sin(6.*x+4.*y+.67*t)+.019*sin(7.*y-3.*x-.52*t)+.007*sin(13.*x+18.*y+.85*t);
float bed=.025+Ground*ripples*(.2+.8*edge);
// Thickness samples include the underfill, core, back and crest.
float zeta=(d<.20)?(.14*d):((d<.60)?(.028+2.36*(d-.20)):(.972+.07*(d-.60)));
zeta+=.045*sin(t+6.*x-4.*y)*sin(3.14159*zeta);
float a=zeta*zeta*edge*Curl;
float2 shear=band*float2(-.335+.088*sin(5.*y+.61*t),.094*cos(.45*t+7.*y))
    +lower*float2(-.08,.213)+side*float2(.178,-.055)+roll*float2(.035,-.123);
float2 xy=q*ext+scale*a*shear;
float z=bed-.038*(1.-zeta)+lift*zeta+.0028*(DataIn.w-.5);
float3 worldPos=OwnerPos+float3(xy,FloorZ+z*scale);
OutPos=worldPos;
OutPrevPos=PosIn;
OutVel=(worldPos-PosIn)/max(Dt,.0001);
OutVeilData=float4(q,d,DataIn.w);
OutSpawnUV=UVIn;
float2 dye=lerp(UVIn,.5+.5*q,.68)+.17*shear*zeta;
OutSampleUV=clamp(dye,.003,.997);
float fade=smoothstep(0.,.48,AgeIn)*smoothstep(0.,max(.05,3.*FadeScale),LifeIn-AgeIn);
OutPhaseLife=fade;
float size16=Grain*(.87+.26*DataIn.w)*(.55+.45*fade)*smoothstep(0.,.12,fade);
OutSpriteSize=float2(size16,size16);
OutAlive=AliveIn;
""",common+"""
Dt:float:Engine.DeltaTime TimeIn:float:System.Age PosIn:position:Particles.Position UVIn:vec2:Particles.SpawnUV
AgeIn:float:Particles.Age LifeIn:float:Particles.Lifetime DataIn:vec4:Particles.P23VeilData AliveIn:bool:DataInstance.Alive
Hero:float:User.HeroFormationScale Ground:float:User.GroundDepthWave Curl:float:User.OverhangCurl
Grain:float:User.GrainSize FadeScale:float:User.FadeOutDurationScale""","""
OutPos:position:Particles.Position OutPrevPos:position:Particles.Previous.Position OutVel:vec3:Particles.Velocity
OutSpawnUV:vec2:Particles.SpawnUV OutSampleUV:vec2:SampleTexture.UV OutSpriteSize:vec2:Particles.SpriteSize
OutVeilData:vec4:Particles.P23VeilData OutAlive:bool:DataInstance.Alive OutPhaseLife:float:Particles.PhaseLife""")
module('ApplyColor',r"""
float3 pigment=pow(max(SampledColor.rgb,0.),float3(1.16,1.16,1.16));
float3 albedo=(Mode<.5)?float3(.28,.28,.28):pigment;
OutColor=float4(albedo*(1.+Contrast*(DataIn.w-.5)),Fade);
""","""SampledColor:color:Particles.Color Mode:float:User.ColorMode DataIn:vec4:Particles.P23VeilData
Contrast:float:User.MineralGrainContrast Fade:float:Particles.PhaseLife""","OutColor:color:Particles.Color")
r=write('compile16',n('compile_niagara_system',force=True))
i=write('issues16',n('get_niagara_stack_issues'))
print(r.get('compile_healthy'),str(r.get('errors'))[:500],str(i)[:650])
assert r.get('compile_healthy') and not r.get('errors') and i['error_count']==0
py(f"""assert unreal.EditorAssetLibrary.save_loaded_asset(unreal.load_asset('{asset}'),False)""")
