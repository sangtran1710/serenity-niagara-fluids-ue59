from forge import *
refs=['knowledge://'+(D.parent/'SerenityFlowUE59/Plugins/VFXForge/Docs'/k).as_posix() for k in ['NiagaraProductionPlaybook.md','NiagaraResearch58/Architecture/05_NiagaraParametersAndCollectionsArchitecture.md']]
for ref in refs:
 print(str(call('Knowledge','read_playbook_context',dict(source_ids=[ref],max_characters=6500)))[:290])
a=call('Knowledge','create_visual_analysis',dict(domain='niagara',target_asset_path=base+'NS_Scratch_V18_FoldedCurrents',
 request_summary='V18 GPU lit granular bed and asymmetric folds, active studio captures.',
 observations=['TARGET_01 has dense shaded crevices and colour strata','V17 blunt tube-like lips and overlarge static palette bands','V17 spatially coarse folds and moving dither ratio 0.370 on central ROI'],
 constraints=['UE 5.9 scratch only','3:4','single writer'],
 knowledge_refs=refs,visual_structure=dict(silhouette='S ridge and small curls rising from a bed',topology='filled volume',spatial_organization='multiscale asymmetry',motion_model='advected parcels in evolving folds',value_structure='raking light with visible underfill',color_structure='V17 palette in material coordinates',layer_decomposition=['bed','overhang','fine grains'],performance_constraints=['1080p60 target'],representation_constraints=['depth and shadows','no additive']),
 hypotheses=[dict(id='volume',representation='Persistent bed, rolling advected sheets and shared axial vortices',rationale='retain a continuous underfill below the lobes',implementation_steps=['balance fill with temporal AA','entrain full XYZ parcels','integrate curl and transport pigment','capture neutral and color','validate SimCache and decoded temporal ratio'],expected_strengths=['density','motion'],failure_risks=['undersampling','poor shadow contrast']),dict(id='grid',representation='3D grid',rationale='transfer mass through cells',implementation_steps=['rasterize','project','sample'],expected_strengths=['fluid dynamics'],failure_risks=['high memory'])],rejection_criteria=['holes','no relief','static motion']))
print(str(a)[:350])
aid=a['analysis_id']
print(str(call('Knowledge','approve_visual_analysis',dict(analysis_id=aid,selected_hypothesis_id='volume')))[:240])
(D/'aid18.txt').write_text(aid)
