import cv2,glob,os
print('cv2',cv2.__version__)
for p in glob.glob('Deliverables/P26_Lookdev_Preview/*.mp4'):
 c=cv2.VideoCapture(p); fps=c.get(cv2.CAP_PROP_FPS); n=c.get(cv2.CAP_PROP_FRAME_COUNT); print(os.path.basename(p),c.get(cv2.CAP_PROP_FRAME_WIDTH),c.get(cv2.CAP_PROP_FRAME_HEIGHT),fps,n,n/max(fps,1))
