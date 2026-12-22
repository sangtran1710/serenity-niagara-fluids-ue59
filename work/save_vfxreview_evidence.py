import json,shutil, pathlib
root=pathlib.Path('.')
ev=root/'Codex_UE59_Harness'/'CurlContinuum_Research_07'
ev.mkdir(parents=True,exist_ok=True)
# copy authoritative capture manifests and selected frames
src=root/'SerenityFlowUE59'/'Saved'/'Forge'/'Effects'/'CurlContinuum_Research_08'/'Captures'
for d,name in [('01_TransientFrontControl','vfxreview_front_control'),('02_TransientFrontTight','vfxreview_front_tight')]:
    dd=src/d
    if (dd/'sequence_manifest.json').exists(): shutil.copy2(dd/'sequence_manifest.json', ev/f'{name}_sequence_manifest.json')
    for frame in ['01_Frame.png','06_Frame.png','12_Frame.png']:
        if (dd/frame).exists(): shutil.copy2(dd/frame,ev/f'{name}_{frame}')
# copy bridge outputs
for f in ['vfxreview_compile_diag_now.out','capture_vfx_review_sequence_review_capture.out','capture_vfx_review_sequence_review_capture.out','analyze_niagara_bounds_review_now.out','begin_vfx_review_session_session.out','end_vfx_review_session.out']:
    p=root/'work'/f
    if p.exists(): shutil.copy2(p,ev/f)
# write structured summary
summary={
 'engine':'5.9.0-61469031','branch':'ue59-handoff','asset':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08',
 'review_session_id':'6E899F104AF40DD8161B29A86646738C','source_revision':'4EFBF487FAC5390DAAB833581B74D855AC297514',
 'transient_actor':True,'asset_mutated':False,'compile_healthy':True,'technical_validation_passed':True,
 'front_capture':{'capture_id':'D73BA49B46A3B49406C34A9FA52FFD96','frame_count':12,'particle_count_first':402,'particle_count_last':13602,'bounds':{'min':[-500,-500,-100],'max':[500,500,500]},'art_review_status':'not_reviewed'},
 'tight_capture':{'capture_id':'4387ADF64AC822929735CB82C20C85CC','frame_count':12,'particle_count_first':402,'particle_count_last':13602,'camera_distance_cm':398.394,'bounds':{'min':[-500,-500,-100],'max':[500,500,500]},'art_review_status':'not_reviewed'},
 'visual_gate':'FAIL','visual_reason':'Rendered PNGs remain studio/grid dominated with no readable granular silhouette. Bounds are broad emitter union and require a future authored bounds/world fix.',
 'fade_gate':'UNVERIFIED','performance_gate':'UNVERIFIED','simcache_gate':'FAIL_tearing_true','runtime_texture_contract':'PASS','heightfield_warning':'PASS_saved_control'
}
(ev/'vfxreview_transient_capture_summary.json').write_text(json.dumps(summary,indent=2),encoding='utf-8')
print(json.dumps(summary,indent=2))
