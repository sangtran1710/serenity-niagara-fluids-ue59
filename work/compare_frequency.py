import json
for fn in ['work/probe08_baseline_after_restart3.out','work/probe08_frequency_012_fresh.out']:
 j=json.load(open(fn)); sc=j['result']['structuredContent']; print(fn)
 print({'holes':sc['occupancy_audit']['interior_cavitation_hole_bins'],'tearing':sc['occupancy_audit']['cavitation_tearing_detected'],'overhang':sc['camera_hierarchy_and_overhang_audit']['multi_layer_overhang_ratio'],'heightfield':sc['camera_hierarchy_and_overhang_audit']['single_valued_heightfield_collapse_warning'],'speed_p50':sc['aperture_trap_audit']['simcache_physical_speed_p50_cms'],'speed_p90':sc['aperture_trap_audit']['simcache_physical_speed_p90_cms'],'seam':sc.get('worst_seam_p90_cie_de2000'),'package_dirty':sc.get('package_dirty_preserved')})
