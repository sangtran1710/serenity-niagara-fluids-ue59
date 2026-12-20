import cv2,os
p='References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4'; cap=cv2.VideoCapture(p); print('fps',cap.get(cv2.CAP_PROP_FPS),'frames',cap.get(cv2.CAP_PROP_FRAME_COUNT),'size',cap.get(cv2.CAP_PROP_FRAME_WIDTH),cap.get(cv2.CAP_PROP_FRAME_HEIGHT),'duration',cap.get(cv2.CAP_PROP_FRAME_COUNT)/cap.get(cv2.CAP_PROP_FPS));
for i,t in enumerate([0.1,0.5,0.9]):
 cap.set(cv2.CAP_PROP_POS_FRAMES,int(cap.get(cv2.CAP_PROP_FRAME_COUNT)*t)); ok,im=cap.read();
 if ok: cv2.imwrite(f'Deliverables/target_dance_frame_{i}.png',im)
