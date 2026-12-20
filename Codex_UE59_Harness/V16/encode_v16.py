"""Encode original color frames. Remove only connected 0/1 LDR background dither."""
from pathlib import Path
import time, cv2, numpy as np, hashlib, subprocess, json, sys, shutil
root=next(x for x in Path(__file__).resolve().parents if (x/'SerenityFlowUE59').is_dir())
work=root/'_tmp_work'
out=root/'Deliverables/V16'
out.mkdir(parents=True,exist_ok=True)
def border(im):
    return int(max(im[[0,-1]].max(),im[:,[0,-1]].max()))
def get(mode,name):
    path=work/('final_'+mode)/(name+'.png')
    for attempt in range(300):
        if path.exists() and path.stat().st_size>0:
            time.sleep(.015)
            im=cv2.imread(str(path))
            if im is not None: break
        time.sleep(.1)
    else: raise TimeoutError(path)
    assert im.shape==(1080,810,3) and border(im)<=1,(mode,name,border(im))
    matte=cv2.inRange(im,(0,0,0),(1,1,1))
    cv2.floodFill(matte,None,(0,0),127)
    im[matte==127]=0
    assert border(im)==0
    return im
for mode in ['grey','color']:
    for name,view in [('frame_0000','front'),('side','side')]:
        cv2.imwrite(str(out/(mode+'_'+view+'.png')),get(mode,name))
video=out/'V16_3x4_60fps.mp4'
ffmpeg=sys.argv[1] if len(sys.argv)>1 else shutil.which('ffmpeg')
args=[ffmpeg,'-loglevel','error','-y','-f','rawvideo','-pix_fmt','bgr24','-r','60','-s','810x1080','-i','-','-c:v','libx264','-crf','14','-preset','fast','-pix_fmt','yuv420p','-movflags','+faststart',str(video)]
hashes=set()
with subprocess.Popen(args,stdin=subprocess.PIPE) as pipe:
    for i in range(360):
        im=get('color','frame_%04d'%i)
        hashes.add(hashlib.sha256(im).digest())
        pipe.stdin.write(im.tobytes())
    pipe.stdin.close()
    assert pipe.wait()==0
cap=cv2.VideoCapture(str(video))
assert cap.get(5)==60
seen=set()
edge=0
margin=810
motions=[]
i=0
while True:
    ok,im=cap.read()
    if not ok: break
    edge=max(edge,border(im))
    seen.add(hashlib.sha256(im).digest())
    x,y,w,h=cv2.boundingRect(cv2.inRange(im,(0,0,0),(15,15,15))^255)
    margin=min(margin,x,y,810-x-w,1080-y-h)
    if i%12==0:
        g=cv2.cvtColor(im,cv2.COLOR_BGR2GRAY)
        if i:
            flow=cv2.calcOpticalFlowFarneback(prev,g,None,.5,4,27,4,7,1.5,0)
            motions.append(float(np.median(np.linalg.norm(flow[prev>30],axis=1)))*5)
        prev=g
    i+=1
cap.release()
result=dict(frames=i,unique_sources=len(hashes),unique_decoded=len(seen),fps=60,edge_max=edge,min_margin_rgb_above_15=margin,median_12_frame_flow_px_per_second=round(float(np.median(motions)),2))
print(result)
assert edge==0 and i==len(hashes)==len(seen)==360
(out/'video_metrics.json').write_text(json.dumps(result,indent=2))
v=cv2.VideoCapture(str(root/'References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4'))
v.set(1,394)
ok,ref=v.read()
assert ok and ref.shape[0]==ref.shape[1]
ref=cv2.resize(ref,(1080,1080),interpolation=cv2.INTER_AREA)
cv2.imwrite(str(out/'TARGET_01_vs_V16.png'),np.hstack([ref,np.full((1080,2,3),105,np.uint8),get('color','frame_0000')]))
