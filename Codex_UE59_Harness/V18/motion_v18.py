"""Estimate one-frame motion and residuals in the same central crop for both clips."""
import cv2
import numpy as np
import json
from pathlib import Path
root = Path(__file__).resolve().parents[2] / 'Deliverables'

def test(version):
    cap=cv2.VideoCapture(str(root/version/(version+'_3x4_60fps.mp4')))
    count=0
    values=[]
    y,x=np.mgrid[:800,:590].astype(np.float32)
    while True:
        ok,im=cap.read()
        if not ok:break
        crop=im[140:940,110:700]
        if count%6==0:
            prev=cv2.cvtColor(crop,cv2.COLOR_BGR2GRAY)
        if count%6==1:
            gray=cv2.cvtColor(crop,cv2.COLOR_BGR2GRAY)
            flow=cv2.calcOpticalFlowFarneback(prev,gray,None,.5,4,21,4,7,1.5,0)
            dst=cv2.remap(gray,x+flow[:,:,0],y+flow[:,:,1],cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT)
            speed=np.linalg.norm(flow,axis=2)
            values.append([float(np.percentile(speed,75)*60),float(cv2.absdiff(prev,gray).mean()),
                           float(cv2.absdiff(prev,dst).mean())])
        count+=1
    cap.release()
    assert count==360
    return dict(zip(['p75_px_per_s','raw_gray_d1','warped_gray_d1'],np.mean(values,axis=0).round(4).tolist()))

report={v:test(v) for v in ['V17','V18']}
print(report)
(root/'V18'/'flow.json').write_text(json.dumps(report,indent=2)+'\n')
