import cv2,glob,os
os.makedirs('Deliverables/Reference_Video_Thumbs',exist_ok=True)
for p in glob.glob('References/**/*',recursive=True):
 if os.path.splitext(p)[1].lower() not in ['.mov','.mp4']: continue
 cap=cv2.VideoCapture(p); n=int(cap.get(cv2.CAP_PROP_FRAME_COUNT));
 for k,t in enumerate([0.2,0.5,0.8]):
  cap.set(cv2.CAP_PROP_POS_FRAMES,int(n*t)); ok,im=cap.read()
  if ok: cv2.imwrite(f'Deliverables/Reference_Video_Thumbs/{os.path.basename(p)}_{k}.jpg',im)
