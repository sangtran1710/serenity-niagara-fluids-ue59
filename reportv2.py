import json,hashlib,datetime,os
p='Deliverables/H2_Carrier_Field_V2_Probe';
def sha(f): return hashlib.sha256(open(f,'rb').read()).hexdigest()
report={'timestamp_utc':datetime.datetime.utcnow().isoformat()+'Z','analysis_id':'analysis-E88D125740FF34BC7B6D28B5FB01339E','asset':'/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Field_V2','save_asset':False,'topology':'4 emitters present including unexpected Carrier0; Carrier_Hero/Medium/Small added; RibbonRenderer default material','compile':{'path':p+'/get_niagara_compile_diagnostics.json','healthy':True,'errors':0,'warnings':0},'stack':{'path':p+'/get_niagara_stack_issues.json','issues':0},'captures':[],'verdict':'FAIL'}
for n in ['front','vertical_3x4']:
 f=f'{p}/{n}/CaptureManifest.json'; j=json.load(open(f)); report['captures'].append({'path':f,'sha256':sha(f),'resolution':[j['width'],j['height']],'dt':j['dt'],'warmup_ticks':j['warmup_ticks'],'seed':j['seed'],'summary':{'mean_luma':sum(x['mean_luma'] for x in j['frames'])/len(j['frames']),'coverage':sum(x['active_coverage'] for x in j['frames'])/len(j['frames']),'max_edge':max(x['max_edge_touch_ratio'] for x in j['frames']),'optical_speed':max(x['optical_speed_p50_px_per_sec'] for x in j['frames'])}})
report['fail_matrix']={'camera_ward_tip':'fail','scale_hierarchy':'fail','ground_curl_continuity':'fail','slow_fade':'unproven','1x1':'fail','3x4':'fail','60fps':'unproven'}
open(p+'/H2_Carrier_Field_V2_Report.json','w').write(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
