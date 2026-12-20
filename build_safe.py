import json
j=json.load(open('SP_P23_CurlVeilUpdate_graph.json')); t=json.loads(j['result']['content'][0]['text']); n=[x for x in t['nodes'] if 'CustomHlsl' in x.get('class','')][0]
h=n['custom_hlsl']; marker='float3 vel_new = lerp(VelIn, u, 1.0 - exp(-7.8 * dt));'
insert='''float tip_z = smoothstep(48.0, 82.0, zr);\nfloat tip_age = 1.0 - smoothstep(0.38, 0.92, nAge);\nfloat role_tip = (role_i == 0) ? 1.0 : 0.72;\nfloat hero_tip = lerp(0.85, 1.18, saturate(HeroFormationScale));\nfloat tip_pull = 3.2 * tip_z * tip_age * role_tip * hero_tip;\n'''
assert marker in h and 'float tip_z' not in h
h=h.replace(marker,insert+marker+'\nvel_new.x -= tip_pull;\nvel_new.y += 0.55 * sin(PhaseLifeIn * 6.283185 + zr * 0.08) * tip_z * tip_age;')
inputs=[]; outputs=[]
for p in n['pins']:
 name=p['name']; typ=p['niagara_type'];
 if p['direction']=='input' and name not in ('Add',):
  mp={'NiagaraFloat':'float','NiagaraPosition':'position','Vector3f':'vec3','Vector2f':'vec2','Vector4f':'vec4','NiagaraBool':'bool','NiagaraInt32':'int'}[typ]; src=p['links'][0]['pin_name'] if p.get('links') else None
  # exact source mapping from linked pin names
  srcmap={'DeltaTime':'Engine.DeltaTime','SystemAge':'System.Age','OwnerPos':'Engine.Owner.Position','PosIn':'Particles.Position','VelIn':'Particles.Velocity','UVIn':'Particles.SpawnUV','AgeIn':'Particles.Age','LifetimeIn':'Particles.Lifetime','PhaseLifeIn':'Particles.PhaseLife','VeilDataIn':'Particles.P23VeilData','AliveIn':'DataInstance.Alive','FloorZ':'User.FloorZ','ColorMode':'User.ColorMode','VeilScale':'User.CurtainThinness','MineralGrainContrast':'User.MineralGrainContrast','GrainSize':'User.GrainSize','BoxHalfExtentX':'User.BoxHalfExtentX','BoxHalfExtentY':'User.BoxHalfExtentY','HeroFormationScale':'User.HeroFormationScale','GroundDepthWave':'User.GroundDepthWave'}
  inputs.append({'name':name,'type':mp,'source_parameter':srcmap[name]})
 else:
  if p['direction']=='output' and name not in ('Add',):
   typ={'NiagaraFloat':'float','NiagaraPosition':'position','Vector3f':'vec3','Vector2f':'vec2','Vector4f':'vec4','NiagaraBool':'bool','NiagaraInt32':'int'}[typ]
   targ={'OutPos':'Particles.Position','OutPrevPos':'Particles.Previous.Position','OutVel':'Particles.Velocity','OutSpawnUV':'Particles.SpawnUV','OutSampleUV':'Particles.SampleUV','OutSpriteSize':'Particles.SpriteSize','OutVeilData':'Particles.P23VeilData','OutAlive':'DataInstance.Alive'}[name]
   outputs.append({'name':name,'type':typ,'target_parameter':targ})
print(json.dumps({'hlsl':h,'inputs':inputs,'outputs':outputs}))
