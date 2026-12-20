from PIL import Image
import json,glob,os,hashlib,statistics
src='Deliverables/Stage1_P25N_Proof_Active/frame_0015.png'; out='Deliverables/Validation_AfterRestart'; im=Image.open(src).convert('RGB'); W,H=im.size
crops={'1x1_center':( (W-H)//2,0,(W+H)//2,H), '3x4_center':((W-int(H*3/4))//2,0,(W+int(H*3/4))//2,H)}
rows=[]
for name,box in crops.items():
 p=os.path.join(out,name+'.png'); im.crop(box).save(p); b=open(p,'rb').read(); rows.append({'name':name,'source':src,'source_sha256':hashlib.sha256(open(src,'rb').read()).hexdigest(),'crop_box':box,'width':Image.open(p).width,'height':Image.open(p).height,'sha256':hashlib.sha256(b).hexdigest(),'edge_touch_metric':'not available from crop-only inspection','active_coverage_metric':'not available from crop-only inspection'})
json.dump({'tool':'PIL crop from existing 1920x1080 frame','source_manifest':'Deliverables/Stage1_P25N_Proof_Active/CaptureManifest.json','source_resolution':[W,H],'rows':rows,'limitations':['Derived crops are not fresh 1:1 or 3:4 captures','No independent edge/coverage metric can be claimed from these crops']},open(os.path.join(out,'framing_checks.json'),'w'),indent=2)
print(json.dumps(rows,indent=2))
