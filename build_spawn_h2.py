import json
j=json.load(open('SP_P23_CurlVeilSpawn_graph.json')); t=json.loads(j['result']['content'][0]['text']); n=[x for x in t['nodes'] if 'CustomHlsl' in x.get('class','')][0]; h=n['custom_hlsl']
marker='float role_branch = (float)(role + (is_butt ? 2 : 0)) + clamp(is_tall_0, 0.002, 0.995);'
insert='''float form_scale = (h_role < 0.25) ? 0.55 : ((h_role < 0.72) ? 1.0 : 1.55);\nfloat tip_mask_spawn = smoothstep(0.72, 0.98, is_tall_0) * smoothstep(0.20, 0.92, spire_sp);\nfloat camera_ward_reach = lerp(4.0, 18.0, saturate(HeroFormationScale)) * tip_mask_spawn * lerp(0.72, 1.18, form_scale / 1.55);\nfloat3 camera_ward = float3(-camera_ward_reach, 0.0, 0.0);\nh_sz *= form_scale;\n'''
assert marker in h and 'camera_ward_reach' not in h
h=h.replace(marker,marker+'\n'+insert)
h=h.replace('OutPos = OwnerPos + float3(p_xy.x, p_xy.y, FloorZ + z_rel_sp);','OutPos = OwnerPos + float3(p_xy.x, p_xy.y, FloorZ + z_rel_sp) + camera_ward;')
h=h.replace('OutVel = float3(ev_vg.x, ev_vg.y, uz_apron);','OutVel = float3(ev_vg.x - 0.65 * tip_mask_spawn * camera_ward_reach, ev_vg.y, uz_apron);')
inputs=[]; outputs=[]
for p in n['pins']:
 if p['direction']=='input' and p['name']!='Add':
  mp={'NiagaraFloat':'float','NiagaraPosition':'position','NiagaraInt32':'int','Vector3f':'vec3','Vector2f':'vec2','Vector4f':'vec4','NiagaraBool':'bool'}[p['niagara_type']]
  src={'UniqueID':'Particles.UniqueID','SystemAge':'System.Age','OwnerPos':'Engine.Owner.Position','FloorZ':'User.FloorZ','ColorMode':'User.ColorMode','BoxHalfExtentX':'User.BoxHalfExtentX','BoxHalfExtentY':'User.BoxHalfExtentY','HeroFormationScale':'User.HeroFormationScale','FadeOutDurationScale':'User.FadeOutDurationScale','GroundDepthWave':'User.GroundDepthWave'}[p['name']]
  inputs.append({'name':p['name'],'type':mp,'source_parameter':src})
 elif p['direction']=='output' and p['name']!='Add':
  mp={'NiagaraFloat':'float','NiagaraPosition':'position','NiagaraInt32':'int','Vector3f':'vec3','Vector2f':'vec2','Vector4f':'vec4','NiagaraBool':'bool'}[p['niagara_type']]
  targ={'OutPos':'Particles.Position','OutPrevPos':'Particles.Previous.Position','OutVel':'Particles.Velocity','OutSpawnUV':'Particles.SpawnUV','OutLifetime':'Particles.Lifetime','OutPhaseLife':'Particles.PhaseLife','OutVeilData':'Particles.P23VeilData','OutSpriteSize':'Particles.SpriteSize'}[p['name']]
  outputs.append({'name':p['name'],'type':mp,'target_parameter':targ})
print(json.dumps({'hlsl':h,'inputs':inputs,'outputs':outputs}))
