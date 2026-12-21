import json, pathlib, datetime
root=pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07')
def textjson(path):
 raw=pathlib.Path(path).read_text(errors='ignore')
 try:
  j=json.loads(raw)
  if 'result' in j and 'content' in j['result']:
   return json.loads(j['result']['content'][0]['text'])
  return j
 except Exception:
  return {'raw_parse_failed':True,'path':str(path),'tail':raw[-1000:]}
probe=textjson('work/probe08_after_actor_capture.out')
verify=textjson('work/verify08_after_actor_capture.out')
cap=textjson('work/deterministic_capture_world.out')
out={'timestamp_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),'research_asset':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08','bridge':'127.0.0.1:19090','capture_mode':cap.get('capture_mode'),'capture_summary':cap.get('summary_metrics'),'simcache':{'pass':probe.get('simcache_probe_pass'),'alive':probe.get('total_alive_particles'),'speed_p50_cms':probe.get('emitters',[{}])[0].get('speed_p50_cms'),'speed_p90_cms':probe.get('emitters',[{}])[0].get('speed_p90_cms'),'holes':probe.get('occupancy_audit',{}).get('interior_cavitation_hole_bins'),'tearing':probe.get('occupancy_audit',{}).get('cavitation_tearing_detected'),'overhang':probe.get('camera_hierarchy_and_overhang_audit',{}).get('multi_layer_overhang_ratio'),'heightfield_warning':probe.get('camera_hierarchy_and_overhang_audit',{}).get('single_valued_heightfield_collapse_warning')},'runtime_contract':verify.get('runtime_contracts_pass'),'black_zero_lift':verify.get('pure_black_zero_lift_contract',{}).get('black_zero_lift_verified'),'continuity_ratio':verify.get('live_swap_zero_reset_contract',{}).get('continuity_ratio'),'trajectory_error_cm':verify.get('live_swap_zero_reset_contract',{}).get('median_trajectory_error_cm'),'white_response':verify.get('pure_black_zero_lift_contract',{}).get('max_white_response_rgb'),'notes':['Actor/component binding produced nonzero capture metrics in active_editor_world.','Representative PNG remains visually dominated by studio grid and does not constitute neutral-grey target match.','Capture optical motion is ~0.36 px/s, so optical-flow and performance gates remain unresolved.']}
(root/'world_capture_runtime_checkpoint_20261221.json').write_text(json.dumps(out,indent=2))
report=pathlib.Path('ANTI_REVIEW_RESEARCH_08_STATUS.md')
with report.open('a',encoding='utf-8') as f:
 f.write('\n\n## Live world capture checkpoint (2026-12-21)\n')
 f.write('- MCP bridge recovered on `127.0.0.1:19090`. Approved evidence analysis `analysis-F25C98C04624BBECC8C0AFA0D4F8C178` was used only to spawn a Research_08 actor in the active editor world. FastTrack and Research_06 were untouched.\n')
 f.write('- `niagara_deterministic_capture` with `actor_label=Research08_CaptureActor`, explicit component path, and `isolated_preview=false` completed 30 frames at 640x360. Summary metrics were mean luma `0.02078`, active coverage `0.82695`, optical speed p50 `0.361 px/s`, and `four_edge_clean=false`.\n')
 f.write('- The representative frame is dominated by the studio grid. This is valid non-empty capture evidence but fails the neutral-grey/direct visual match gate. Optical motion is too low to claim flow or performance.\n')
 f.write('- Runtime black/white contract was rerun after actor binding and remains PASS. Continuity ratio `1.0`, trajectory error `0.836 cm`, pure-black zero-lift `true`, HDR black `0`, white response `14.664`.\n')
 f.write('- SimCache remains FAIL at saved SpawnRate `24000`: alive `23602`, speed p50/p90 `50.646/65.035 cm/s`, cavitation holes `12`, tearing `true`, overhang `0.4444`, heightfield warning `false`.\n')
 f.write('- No goal completion is claimed. Fade, authoritative performance/hitch, neutral-grey target match, color/flow, optical flow, video, and warning-free cold-load gates remain unresolved.\n')
