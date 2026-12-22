import json
raw=open('work/probe08_tip_candidate_continuation.out',encoding='utf-8').read(); i=raw.find('{'); o=json.loads(raw[i:]); d=json.loads(o['result']['content'][0]['text']);
for e in d.get('emitters',[]): print(e.get('emitter_name'),e.get('speed_p50_cms'),e.get('speed_p90_cms'),e.get('cavitation_tearing_detected'))
print('pass',d.get('simcache_probe_pass'),'holes',d.get('occupancy_audit',{}).get('interior_cavitation_hole_bins'),'overhang',d.get('camera_hierarchy_and_overhang_audit',{}).get('multi_layer_overhang_ratio'),'heightfield',d.get('camera_hierarchy_and_overhang_audit',{}).get('single_valued_heightfield_collapse_warning'))
