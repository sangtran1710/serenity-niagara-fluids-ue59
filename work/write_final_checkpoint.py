import json,pathlib
p=pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07/gpu_clean_sampletexture_checkpoint.json')
j=json.loads(p.read_text()); j['change'].update({'stock_emitters_removed':['ParticleSourceEmitter','Advect_Particles_With_Grid','Grid3D_Gas_Master_Emitter'],'clean_color_module_enabled':False,'spawn_rate':12000,'spawn_hlsl':'six-layer deterministic 3D spawn with X/Y spread'})
j['verification'].update({'runtime_contracts_pass':True,'black_zero_lift_verified':True,'max_simcache_black_rgb':0.0,'max_rendered_hdr_black_rgb':0.0,'white_contrast_verified':True,'latest_simcache':{'simcache_probe_pass':False,'alive_count':11801,'speed_p50_cms':50.5633683837,'speed_p90_cms':65.2122187765,'multi_layer_overhang_ratio':0.4615384615,'max_observed_hollow_gap_cm':43.5867443,'single_valued_heightfield_collapse_warning':False,'cavitation_tearing_detected':True,'optical_flow_measured':False}})
j['decision']='Strong structural checkpoint for anti review. Runtime texture contract passes, but cavitation tearing and optical-flow/fade/performance/video gates remain incomplete.'
p.write_text(json.dumps(j,indent=2),encoding='utf8')
