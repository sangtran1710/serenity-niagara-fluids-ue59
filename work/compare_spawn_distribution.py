import json
for f in ['work/probe08_spawn24000.out','work/probe08_spawn_distribution_ab.out']:
 j=json.load(open(f))['result']['structuredContent']; e=j['emitters'][0]
 print('\n',f)
 print('pass',j.get('simcache_probe_pass'),'alive',e.get('alive_count'),'speed',e.get('speed_p50_cms'),e.get('speed_p90_cms'),'holes',j['occupancy_audit'].get('interior_cavitation_hole_bins'),'tear',j['occupancy_audit'].get('cavitation_tearing_detected'),'overhang',j['camera_hierarchy_and_overhang_audit'].get('multi_layer_overhang_ratio'),'hf',j['camera_hierarchy_and_overhang_audit'].get('single_valued_heightfield_collapse_warning'),'seam',j.get('worst_seam_p90_cie_de2000'),'fade',j.get('fade_audit'))
