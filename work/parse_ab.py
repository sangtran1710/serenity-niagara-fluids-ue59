import json
j=json.load(open('work/probe08_spawn_distribution_ab.out'))['result']['structuredContent']
print(json.dumps(j,indent=2)[:5000])
for e in j.get('emitters',[]):
 print(e.get('emitter_name'),e.get('alive_count'),e.get('speed_p50_cms'),e.get('speed_p90_cms'),e.get('cavitation_holes'),e.get('cavitation_tearing_detected'),e.get('multi_layer_overhang_ratio'),e.get('single_valued_heightfield_collapse_warning'))
print('keys',j.keys())
