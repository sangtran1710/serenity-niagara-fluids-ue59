from pathlib import Path
import cv2,numpy as np,json
d=Path('Deliverables/V13')
cap=cv2.VideoCapture(str(next(Path('References').glob('TARGET_01*mp4'))))
ims=[]
for n in [54,240,394,498,668,882]:
 cap.set(1,n)
 ok,im=cap.read()
 assert ok
 ims.append(cv2.resize(im,(352,352),interpolation=cv2.INTER_AREA))
 if n==394: cv2.imwrite(str(d/'master_394.png'),im)
cv2.imwrite(str(d/'master_times.jpg'), np.vstack([np.hstack(ims[:3]),np.hstack(ims[3:])]))
b=cv2.imread(str(next(Path('References').rglob('*12Step*jpg'))))
cv2.imwrite(str(d/'board.jpg'),cv2.resize(b,(850,int(850*b.shape[0]/b.shape[1])),interpolation=cv2.INTER_AREA))
a=np.arange(1,6001,dtype=np.float32)
res={}
for label,x,y in [('V8',.61803398875,.38196601125),('V13',.5698402910,.4382892750)]:
 u,v=a*x%1,a*y%1
 res[label]=dict(corr=float(np.corrcoef(u,v)[0,1]),near_diagonal=int(np.sum(np.abs(u+v-1)<.001)),occupied_bins=int(np.count_nonzero(np.histogram2d(u,v,64,range=[[0,1],[0,1]])[0])))
print(res)
(d/'sampling_test.json').write_text(json.dumps(res,indent=2))
