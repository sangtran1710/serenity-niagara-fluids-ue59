from pathlib import Path
import cv2, json, numpy as np
root=Path('_tmp_work/FastTrack_CopyOnly')
for name in ['candidate_saturation_strip.jpg','target_strip.jpg']:
 im=cv2.imread(str(root/name));
 # split four panels based on non-black bounding boxes / equal 4 strips
 h,w=im.shape[:2]; panels=[]
 if name.startswith('candidate'):
  # black gutters, threshold nonblack
  gray=cv2.cvtColor(im,cv2.COLOR_BGR2GRAY); col=(gray>8).sum(0); runs=[]; on=False
  for i,v in enumerate(col):
   if v>h*.15 and not on: st=i;on=True
   if on and (v<=h*.15 or i==w-1): runs.append((st,i));on=False
  panels=[im[:,a:b] for a,b in runs]
 else:
  # target strip has four equal panels with small gutters
  panels=[im[:,i*w//4:(i+1)*w//4] for i in range(4)]
 out={'source':name,'shape':list(im.shape),'panels':[]}
 for idx,p in enumerate(panels):
  g=cv2.cvtColor(p,cv2.COLOR_BGR2GRAY)
  # foreground relative to panel background, use local gradient and saturation
  hsv=cv2.cvtColor(p,cv2.COLOR_BGR2HSV)
  sat=hsv[:,:,1]
  grad=cv2.Laplacian(g,cv2.CV_32F).var()
  out['panels'].append({'index':idx,'mean_rgb':[float(x) for x in p.mean((0,1))[::-1]],'gray_std':float(g.std()),'sat_mean':float(sat.mean()),'sat_p95':float(np.percentile(sat,95)),'gradient_var':float(grad)})
 Path(root/(name.replace('.jpg','_metrics.json'))).write_text(json.dumps(out,indent=2))
 print(json.dumps(out,indent=2))

