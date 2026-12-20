import cv2,glob,os
for p in glob.glob('References/**/*',recursive=True):
 if os.path.splitext(p)[1].lower() in ['.mov','.mp4']:
  cap=cv2.VideoCapture(p); print(p,'fps',cap.get(cv2.CAP_PROP_FPS),'frames',cap.get(cv2.CAP_PROP_FRAME_COUNT),'size',cap.get(cv2.CAP_PROP_FRAME_WIDTH),cap.get(cv2.CAP_PROP_FRAME_HEIGHT),'dur',cap.get(cv2.CAP_PROP_FRAME_COUNT)/max(1,cap.get(cv2.CAP_PROP_FPS)))
