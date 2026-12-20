import cv2, numpy as np, json, os
p='References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4'; cap=cv2.VideoCapture(p); n=int(cap.get(cv2.CAP_PROP_FRAME_COUNT)); fps=cap.get(cv2.CAP_PROP_FPS); frames=[]
for idx in np.linspace(0,n-1,12).astype(int):
 cap.set(cv2.CAP_PROP_POS_FRAMES,int(idx)); ok,im=cap.read()
 if ok: frames.append(cv2.cvtColor(im,cv2.COLOR_BGR2RGB))
arr=np.stack(frames); gray=np.mean(arr,axis=3); dif=np.mean(np.abs(gray[1:]-gray[:-1]),axis=(1,2));
# rough activity excludes border 4%
roi=arr[:,int(.04*arr.shape[1]):int(.96*arr.shape[1]),int(.04*arr.shape[2]):int(.96*arr.shape[2])]
# color quantile and coverage non-neutral saturation
mx=roi.max(3); mn=roi.min(3); sat=(mx-mn)/(mx+1e-6); cov=(sat>.12).mean((1,2));
print(json.dumps({'frames':n,'fps':fps,'duration_s':n/fps,'sample_mean_abs_frame_diff':float(dif.mean()),'sample_diff_minmax':[float(dif.min()),float(dif.max())],'saturated_coverage_mean':float(cov.mean()),'saturated_coverage_minmax':[float(cov.min()),float(cov.max())]},indent=2))
