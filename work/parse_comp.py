import json
j=json.load(open('work/inspect_niagara_components_capture.out')); x=json.loads(j['result']['content'][0]['text']); c=x['components'][0]; print(c['tick_enabled'],c['is_active'],c['world_bounds']); print(x['live_particle_counts_measured'],x['total_live_particle_count'])
